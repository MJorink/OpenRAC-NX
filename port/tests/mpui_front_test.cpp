// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Tests the online front end (mpui/front) on a canvas that only records: which screen follows the
// game's stage, that each choice sends the command it names, that nothing is answered twice, and
// that no order of presses breaks a screen or prints outside the picture.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "game/common/debug/online_settings.h"
#include "game/common/lib/mp_profile_walk.h"
#include "mpui/front/chrome.h"
#include "mpui/front/front.h"
#include "mpui/front/icons.h"
#include "mpui/front/keys.h"
#include "mpui/front/look.h"
#include "mpui/front/theme.h"
#include "mpui/words.h"
#include "openrac/mp_front_settings.h"
#include "tests/check.h"

namespace {

using namespace openrac::mpui::front;

// ---- The canvas ----

// Keeps the texts of the last frame. Every character is as wide as a capital, wider than the
// game's fonts print most texts, so a line that fits here fits there.
class Recorder : public Canvas {
public:
    struct Line {
        Point at;
        float wide = 0.0f;
        float high = 0.0f;  // The actual letter height after fitting the line.
        std::string text;
        std::optional<Area> clip;  // The clip in force when it was drawn.
        TextStyle style;
    };

    explicit Recorder(float width) : m_width(width) {}

    void start() {
        lines.clear();
        icons.clear();
        focus = marked = {};
        thumb = {};
        unknown = 0;
        hourglasses = 0;
        winner_cup = false;
        broken = 0;
    }

    float width() const override { return m_width; }

    float pixel() const override { return 0.5f; }

    void quad(const Point (&corners)[4], const Colour (&colours)[4]) override {
        // Observe the drawn selection and thumb, including how far a drag actually moved them.
        const Colour ink = colours[0];

        const Area box{
            corners[0].x, corners[0].y, corners[3].x - corners[0].x, corners[3].y - corners[0].y
        };
        const auto drawn_in = [ink](const Colour& colour) {
            return ink.r == colour.r && ink.g == colour.g && ink.b == colour.b;
        };
        const bool deadlocked = &look() == &kDeadlocked;

        // Rules may have the same ink, but are much thinner than a selected control. Deadlocked's is
        // red from the dark corner 0x0A0936 (mpui/steel.cpp), and at full strength.
        if (deadlocked ? ink.r == 0x36 && ink.g == 0x09 && ink.b == 0x0A && ink.a > 0.74f
                       : drawn_in(theme::kBar) && box.w > 8 && box.h > 5
                             && std::abs(ink.a - theme::kBar.a) < 0.001f) {
            focus = box;
            marked = m_clip ? intersect(box, *m_clip) : box;
        }

        // The list uses a three-unit thumb, bright while held; Deadlocked's is as wide as its bar.
        if (deadlocked
                ? drawn_in({0, 0, 0, 0.0f}) && std::abs(box.w - look().bar) < 0.01f && box.h > 10
                : drawn_in(theme::kLineHot) && box.w == 3 && box.h > 10 && ink.a > 0.74f) {
            thumb = box;
        }

        for (const Point corner : corners) {
            broken += std::isfinite(corner.x) && std::isfinite(corner.y) ? 0 : 1;
        }

        for (const Colour colour : colours) {
            broken += colour.a >= 0.0f && colour.a <= 1.001f ? 0 : 1;
        }
    }

    float text_width(std::string_view text, TextStyle style) const override {
        float characters = 0.0f;

        for (const char c : text) {
            characters += (static_cast<unsigned char>(c) & 0xC0u) == 0x80u ? 0.0f : 1.0f;
        }

        return characters * style.size * 0.5f * style.across;
    }

    // Leaves unequal side bearings, room for accents and a deeper foot for descenders.
    [[nodiscard]] Area text_ink(std::string_view text, TextStyle style) const override {
        const float em = style.size * style.across;
        // The two test fonts have different capital rows within the line.
        const float top = style.font == Font::WIDE ? 0.04f : 0.12f;
        // A Q or a lower-case descender reaches below the capitals.
        const float foot = text.find_first_of("Qgjpqy") == text.npos ? 0.74f : 0.98f;

        return {
            0.03f * em,
            top * style.size,
            text_width(text, style) - 0.2f * em,
            (foot - top) * style.size
        };
    }

    // Records the bounds of each printed line, including the separate shadow pass.
    void text(Point at, std::string_view text, TextStyle style, Colour) override {
        broken += std::isfinite(at.x) && std::isfinite(at.y) ? 0 : 1;
        lines.push_back(
            {at, text_width(text, style), style.size, std::string(text), m_clip, style}
        );
    }

    void icon(Icon icon, const Area& area, Colour) override {
        unknown += icon == Icon::UNKNOWN_DEVICE;
        icons.push_back(area);
        hourglasses += icon == Icon::HOURGLASS;

        // The cup beside the table is larger than those on the rows.
        winner_cup |= icon == Icon::TROPHY && area.w > theme::kRow;
        broken += std::isfinite(area.x) && area.w >= 0.0f ? 0 : 1;
    }

    bool picture(const Picture&, const Area&, Colour) override { return false; }

    bool shape(int, float, Colour, const std::function<Point(Point)>& place) override {
        const Point middle = place({0.0f, 0.0f});

        broken += std::isfinite(middle.x) && std::isfinite(middle.y) ? 0 : 1;
        return true;
    }

    void clip(const Area* area) override {
        m_clip = area != nullptr ? std::optional(*area) : std::nullopt;
    }

    // Whether a clip is still in force.
    bool clipped() const { return m_clip.has_value(); }

    // Returns whether a text of the last frame contains `part`.
    bool shows(std::string_view part) const {
        for (const Line& line : lines) {
            if (line.text.find(part) != std::string::npos) {
                return true;
            }
        }

        return false;
    }

    Area focus, thumb;
    Area marked;  // As much of the selection as is seen.
    int unknown = 0;
    int hourglasses = 0;
    // Whether the winner's panel drew its stand-in and whether a model is available.
    bool winner_cup = false;
    bool model = false;

    // Imitates a host with or without the winner's model.
    bool hero(int, int, int, const Area&) override { return model; }

    std::vector<Line> lines;
    std::vector<Area> icons;
    int broken = 0;  // Places that are no number, opacities outside 0 to 1.

private:
    float m_width;
    std::optional<Area> m_clip;
};

// One hint on an empty canvas. Only its cap or disc draws quads, including the rim.
class PromptRecorder : public Recorder {
public:
    using Recorder::Recorder;

    void quad(const Point (&corners)[4], const Colour (&colours)[4]) override {
        Recorder::quad(corners, colours);

        // The cut corners and the round rim reach their extremes on different quads.
        for (const Point point : corners) {
            first.x = std::min(first.x, point.x);
            first.y = std::min(first.y, point.y);
            last.x = std::max(last.x, point.x);
            last.y = std::max(last.y, point.y);
        }
    }

    void icon(Icon icon, const Area& area, Colour colour) override {
        Recorder::icon(icon, area, colour);
        symbol = icon;
    }

    // Returns the printed ink in picture coordinates.
    [[nodiscard]] Area ink(const Line& line) const {
        Area box = text_ink(line.text, line.style);

        box.x += line.at.x;
        box.y += line.at.y;
        return box;
    }

    Point first{width(), kPictureHeight};  // Top left of the cap.
    Point last{};                          // Bottom right of the cap.
    Icon symbol = Icon::NONE;              // The pad shape, if any.
};

// A prompt and its command as they appear in either footer.
struct Prompt {
    Press press;             // The key or button to draw.
    const char* label;       // The expected letters, empty for a symbol.
    Icon icon = Icon::NONE;  // The expected symbol.
};

// Measures the symbol's opaque strokes in the icon sheet and maps them to the recorded draw.
Area symbol_ink(Icon icon, const Area& area) {
    // The sheet is the same for every prompt in both looks.
    static const std::vector<std::uint8_t> sheet = draw_icon_sheet();
    const Area cell = icon_cell(icon);
    int left = kIconCell;
    int top = kIconCell;
    int right = 0;
    int bottom = 0;

    // Scan the coverage inside this cell, including its transparent margins.
    for (int y = 0; y < kIconCell; ++y) {
        const int row = (static_cast<int>(cell.y) + y) * kIconSheet + static_cast<int>(cell.x);

        // An edge can fall anywhere along a diagonal.
        for (int x = 0; x < kIconCell; ++x) {
            const int index = row + x;

            // Count a pixel when the stroke covers at least half of it.
            if (sheet[static_cast<std::size_t>(index)] >= 128) {
                left = std::min(left, x);
                top = std::min(top, y);
                right = std::max(right, x + 1);
                bottom = std::max(bottom, y + 1);
            }
        }
    }

    CHECK(left < right && top < bottom);

    return {
        area.x + static_cast<float>(left) * area.w / cell.w,
        area.y + static_cast<float>(top) * area.h / cell.h,
        static_cast<float>(right - left) * area.w / cell.w,
        static_cast<float>(bottom - top) * area.h / cell.h
    };
}

// Returns the foreground of the button, drawn after its shadow and before the command.
Area button_ink(const PromptRecorder& canvas, const Prompt& prompt) {
    CHECK(canvas.symbol == prompt.icon);

    // A symbol has no text of its own.
    if (prompt.icon != Icon::NONE) {
        CHECK(!canvas.icons.empty());

        // A missing draw must fail the checks without reading past the vector.
        return canvas.icons.empty() ? Area{} : symbol_ink(prompt.icon, canvas.icons.back());
    }

    // A standalone button has just the label and its shadow.
    CHECK(canvas.lines.size() >= 2);

    // A missing label has no ink.
    if (canvas.lines.size() < 2) {
        return {};
    }

    CHECK(canvas.lines[1].text == prompt.label);

    return canvas.ink(canvas.lines[1]);
}

// Checks both axes against the drawn rim and the height against the command's capitals.
void check_prompt(Device device, const Prompt& prompt, float width, float height) {
    PromptRecorder canvas(width);
    Ui ui;
    Input input;

    input.device = device;
    ui.begin(canvas, input);

    // The footers choose their own size. Draw the other sizes on their own.
    if (height > 0) {
        const float wide = ui.prompt({12, 20}, height, prompt.press);

        CHECK(wide == ui.prompt_width(height, prompt.press));
    } else {
        ui.hints({{prompt.press, "HOLD"}});
        constexpr float kBandHeight = 32;
        const Area row{0, kPictureHeight - kBandHeight, width, kBandHeight};

        // Exercise the three plates and the single band with the same command.
        if (width == kWideWidth) {
            ui.draw_hints(row, row, row);
        } else {
            ui.draw_foot(row);
        }
    }

    ui.end();
    CHECK(canvas.last.x > canvas.first.x && canvas.last.y > canvas.first.y);
    const float x = (canvas.first.x + canvas.last.x) * 0.5f;
    const float y = (canvas.first.y + canvas.last.y) * 0.5f;
    // Half a display pixel at 720p or 1080p, allowing half a sheet texel for symbols.
    const float pixels = width == kWideWidth ? 720.0f : 1080.0f;
    const float tolerance = std::max(0.5f * kPictureHeight / pixels, 0.5f * height / kIconCell);

    // A footer adds the shadow and foreground of the command after the button.
    if (height == 0) {
        CHECK(
            !canvas.lines.empty() && canvas.lines.back().text == "HOLD"
            && std::abs(canvas.ink(canvas.lines.back()).middle_y() - y) <= tolerance
        );
    }

    const Area label = button_ink(canvas, prompt);

    CHECK(label.w > 0 && label.h > 0);
    CHECK(label.w <= canvas.last.x - canvas.first.x && label.h <= canvas.last.y - canvas.first.y);
    CHECK(std::abs(label.middle_x() - x) <= tolerance);
    CHECK(std::abs(label.middle_y() - y) <= tolerance);
}

// The smaller prompts at both ends of a tab row line up with the tab's capitals.
void test_tab_centres() {
    PromptRecorder canvas(kWideWidth);
    Ui ui;
    Input input;

    input.device = Device::KEYBOARD;
    ui.begin(canvas, input);
    constexpr std::string_view kTabs[] = {"VOICE"};
    constexpr Area kRow{12, 20, 400, 28};

    ui.tabs(kRow, kTabs, 0);
    ui.end();

    // Three labels, each with a shadow and foreground.
    constexpr std::size_t kDraws = 6;

    CHECK(canvas.lines.size() == kDraws);

    // The positions below require all three labels.
    if (canvas.lines.size() != kDraws) {
        return;
    }

    const float middle = (canvas.first.y + canvas.last.y) * 0.5f;
    constexpr float kTolerance = 0.5f * kPictureHeight / 720.0f;

    // The shadow is the first draw of each pair.
    for (std::size_t n = 1; n < kDraws; n += 2) {
        CHECK(std::abs(canvas.ink(canvas.lines[n]).middle_y() - middle) <= kTolerance);
    }
}

// The pad keyboard's character rows and wide space bar centre their ink inside each key.
void test_screen_key_centres() {
    PromptRecorder canvas(kNarrowWidth);
    Ui ui;

    ui.begin(canvas, {});
    ui.edit("name");
    ui.draw_keys();
    ui.end();

    // Ten keys per row at pitch 30. The keyboard starts 12 units inside the box, below the field.
    constexpr float kPitch = 30;
    constexpr float kHalf = 27 * 0.5f;
    constexpr float kLeft = kNarrowWidth * 0.5f - 5 * kPitch;
    constexpr float kTop = theme::kKeysTop + 12 + 26;
    constexpr float kTolerance = 0.01f;

    // Each foreground follows its shadow. The space bar follows two keys of width 1.5 pitches.
    for (const auto& [name, x, y] : std::array{
             std::tuple{"q", kLeft + kHalf, kTop + kPitch + kHalf},
             std::tuple{"?", kLeft + 9 * kPitch + kHalf, kTop + 3 * kPitch + kHalf},
             std::tuple{"Space", kLeft + 4.75f * kPitch - 1.5f, kTop + 4 * kPitch + kHalf},
         }) {
        const auto line = std::find_if(
            canvas.lines.rbegin(), canvas.lines.rend(), [&](const Recorder::Line& item) {
                return item.text == name;
            }
        );

        CHECK(line != canvas.lines.rend());

        // A missing draw has already failed above.
        if (line == canvas.lines.rend()) {
            continue;
        }

        const Area ink = canvas.ink(*line);

        CHECK(std::abs(ink.middle_x() - x) < kTolerance);
        CHECK(std::abs(ink.middle_y() - y) < kTolerance);
    }

    // Shift and Backspace are 1.5 pitches each. Allow half a texel at their drawn size.
    CHECK(canvas.icons.size() == 4 && canvas.symbol == Icon::BACKSPACE);

    // Each shadow is followed by the foreground.
    if (canvas.icons.size() == 4) {
        constexpr float kTexel = 14.0f / kIconCell;
        const Area shift = symbol_ink(Icon::SHIFT, canvas.icons[1]);
        const Area erase = symbol_ink(Icon::BACKSPACE, canvas.icons[3]);

        CHECK(std::abs(shift.middle_x() - (kLeft + 0.75f * kPitch - 1.5f)) <= kTexel * 0.5f);
        CHECK(std::abs(erase.middle_x() - (kLeft + 7.25f * kPitch - 1.5f)) <= kTexel * 0.5f);
        CHECK(std::abs(shift.middle_y() - (kTop + 4 * kPitch + kHalf)) <= kTexel * 0.5f);
        CHECK(std::abs(erase.middle_y() - shift.middle_y()) <= kTexel * 0.5f);
    }
}

// Both pad layouts, including both ways to request View and Select.
constexpr Prompt kXbox[] = {
    {PRESS_ACCEPT, "A"},
    {PRESS_CIRCLE, "B"},
    {PRESS_SQUARE, "X"},
    {PRESS_BACK, "Y"},
    {PRESS_L1, "LB"},
    {PRESS_R1, "RB"},
    {PRESS_L2, "LT"},
    {PRESS_R2, "RT"},
    {PRESS_SELECT, "VIEW"},
    {PRESS_START, "MENU"},
    {PRESS_CHAT, "VIEW"},
    {PRESS_LEFT, "", Icon::LEFT},
    {PRESS_RIGHT, "", Icon::RIGHT},
    {PRESS_UP, "", Icon::UP},
    {PRESS_DOWN, "", Icon::DOWN},
};

constexpr Prompt kPlayStation[] = {
    {PRESS_ACCEPT, "", Icon::CROSS_BUTTON},
    {PRESS_BACK, "", Icon::TRIANGLE_BUTTON},
    {PRESS_CIRCLE, "", Icon::CIRCLE_BUTTON},
    {PRESS_SQUARE, "", Icon::SQUARE_BUTTON},
    {PRESS_L1, "L1"},
    {PRESS_R1, "R1"},
    {PRESS_L2, "L2"},
    {PRESS_R2, "R2"},
    {PRESS_SELECT, "SELECT"},
    {PRESS_START, "START"},
    {PRESS_CHAT, "SELECT"},
};

// Key names, pad letters and shapes share the middle of their button at both window sizes.
void test_prompt_centres() {
    // A zero height uses the footer. The other prompts are smaller and larger than either footer.
    constexpr std::pair<float, float> kSizes[] =
        {{kWideWidth, 0}, {kNarrowWidth, 0}, {kNarrowWidth, 8}, {kWideWidth, 48}};

    // Cover both window proportions.
    for (const auto& [width, height] : kSizes) {
        // Include spaces, descenders and every short name used on the tabs.
        for (const MenuKey& key : kMenuKeys) {
            // A second binding has no prompt.
            if (*key.name) {
                check_prompt(Device::KEYBOARD, {key.press, key.name}, width, height);
            }
        }

        // Only the arrows use the same symbol on both pads.
        for (const Prompt& prompt : kXbox) {
            check_prompt(Device::XBOX, prompt, width, height);

            // Xbox face buttons have letters.
            if (prompt.icon != Icon::NONE) {
                check_prompt(Device::PLAYSTATION, prompt, width, height);
            }
        }

        // PlayStation has four coloured shapes and names for the rest.
        for (const Prompt& prompt : kPlayStation) {
            check_prompt(Device::PLAYSTATION, prompt, width, height);
        }
    }
}

// ---- The state ----

template <std::size_t N>
void put(char (&field)[N], std::string_view text) {
    std::snprintf(field, N, "%.*s", static_cast<int>(text.size()), text.data());
}

// A session with every list filled, some with the longest names their fields hold.
struct World {
    openrac_front_state state{};
    std::array<openrac_front_person, 12> friends{};
    std::array<openrac_front_person, 8> people{};
    std::array<openrac_front_person, 3> blocked{};
    std::array<openrac_front_server, 9> servers{};
    std::array<openrac_front_game, 40> games{};
    std::array<openrac_front_room, 4> rooms{};
    std::array<openrac_front_line, 60> lines{};
    std::array<openrac_front_option, 24> options{};
    std::array<openrac_front_option, 9> filters{};
    std::array<openrac_front_fact, 30> facts{};
    std::array<openrac_front_rank, 25> ranks{};
    std::array<openrac_front_board, 3> boards{
        {{0, "OVERALL", 0}, {1, "SIEGE", 0}, {4, "CLANS", 1}}
    };
    std::array<openrac_front_result, 8> results{};
    std::array<openrac_front_fact, 9> terms{};
    std::array<openrac_front_coop_game, 40> campaigns{};
    std::array<openrac_front_save, 4> saves{};
    std::array<openrac_front_mission, 7> missions{};
    std::array<openrac_front_option, 2> campaign_options{};
    std::array<const char*, 3> pages{"RULES", "WEAPONS", "ADVANCED"};
    std::array<const char*, 2> reasons{"Cheating", "Spam"};
    std::array<const char*, 3> skins{"Ratchet", "Clank", "A skin with a very long name"};
    std::array<std::int32_t, 3> skin_ids{0, 1, 2};

    static openrac_front_person person(
        std::uint64_t key, std::uint32_t flags, std::string_view name
    ) {
        openrac_front_person out{};

        out.key = key;
        out.session = static_cast<std::int32_t>(key);
        out.slot = -1;
        out.flags = flags;
        out.ping = 40;
        out.volume = 100;
        out.rank = 12;
        put(out.name, name);
        put(out.tag, "7F3A");
        put(out.where, "Bakisi Isles, Siege");
        put(out.platform_name, "Linux, PS5 pad");

        return out;
    }

    World() {
        state.stage = OPENRAC_FRONT_STAGE_MENU;
        state.can_chat = state.can_talk = state.social = 1;
        state.me = person(1, OPENRAC_FRONT_SELF | OPENRAC_FRONT_ONLINE_NOW, "Me");
        put(state.motd, "Welcome. Be kind to each other, and have fun out there.");
        put(state.link.server, "OpenRAC Europe");
        state.link.ping = 31;

        for (std::size_t n = 0; n < friends.size(); ++n) {
            const std::uint32_t online =
                n % 2 == 0 ? OPENRAC_FRONT_ONLINE_NOW | OPENRAC_FRONT_JOINABLE : 0;
            friends[n] = person(
                100 + n,
                OPENRAC_FRONT_IS_FRIEND | online,
                n == 3 ? "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW" : "Friend"
            );
        }

        friends[1].flags = OPENRAC_FRONT_REQUESTED;

        for (std::size_t n = 0; n < people.size(); ++n) {
            people[n] = person(
                n + 1,
                OPENRAC_FRONT_ONLINE_NOW | OPENRAC_FRONT_CAN_TALK,
                "Player" + std::to_string(n + 1)
            );
            people[n].slot = static_cast<int>(n);
            people[n].team = static_cast<int>(n % 2);
        }

        people[0].flags |= OPENRAC_FRONT_SELF;
        people[1].flags |= OPENRAC_FRONT_HOST;
        people[2].powers = OPENRAC_FRONT_POWER_KICK | OPENRAC_FRONT_POWER_MUTE_CHAT
                           | OPENRAC_FRONT_POWER_MUTE_VOICE | OPENRAC_FRONT_POWER_BAN
                           | OPENRAC_FRONT_POWER_RENAME;

        for (std::size_t n = 0; n < blocked.size(); ++n) {
            blocked[n] = person(300 + n, OPENRAC_FRONT_BLOCKED, "Blocked");
        }

        for (std::size_t n = 0; n < servers.size(); ++n) {
            servers[n].key = 10 + n;
            servers[n].flags = n == 0 ? OPENRAC_FRONT_SERVER_HERE : OPENRAC_FRONT_SERVER_FAVOURITE;
            servers[n].capacity = 64;
            put(servers[n].name, "Server " + std::to_string(n));
            put(servers[n].about,
                "A server for everyone, with a rather long description that has to be cut or "
                "wrapped.");
        }

        for (std::size_t n = 0; n < games.size(); ++n) {
            games[n].key = 500 + n;
            games[n].flags = n == 1 ? OPENRAC_FRONT_GAME_LOCKED : 0;
            games[n].mode = static_cast<int>(n % 3);
            games[n].players = static_cast<int>(n % 8) + 1;
            games[n].most = 8;
            games[n].seated = 2;
            put(games[n].name,
                n == 2 ? "A game with the longest name that anyone would ever give to a game"
                       : "Game");
            put(games[n].host, "Host");
            put(games[n].map_name, "Metropolis");
            put(games[n].mode_name, "Capture the Flag");
            put(games[n].people[0], "One");
            put(games[n].people[1], "Two");
        }

        for (std::size_t n = 0; n < rooms.size(); ++n) {
            rooms[n].id = static_cast<std::int32_t>(n + 1);
            rooms[n].here = n == 0;
            put(rooms[n].name, "Room");
        }

        for (std::size_t n = 0; n < lines.size(); ++n) {
            lines[n].id = n + 1;
            lines[n].kind = static_cast<int>(n % 5);
            put(lines[n].name, "Speaker");
            put(lines[n].text,
                "A line of chat that is long enough to need a second row on every width of the "
                "picture, or a third.");
        }

        for (std::size_t n = 0; n < options.size(); ++n) {
            options[n].id = static_cast<int>(n + 1);
            options[n].kind = static_cast<int>(n % 6);
            options[n].page = static_cast<int>(n % 3);
            options[n].enabled = 1;
            options[n].step = 0.1f;
            options[n].most = 20;
            put(options[n].label, "OPTION " + std::to_string(n));
            put(options[n].value, "Value");
            put(options[n].help, "What this option does.");
        }

        for (std::size_t n = 0; n < filters.size(); ++n) {
            filters[n] = options[n];
            filters[n].kind =
                n % 2 == 0 ? OPENRAC_FRONT_OPTION_CHOICE : OPENRAC_FRONT_OPTION_TOGGLE;
        }

        for (std::size_t n = 0; n < facts.size(); ++n) {
            facts[n].page = static_cast<int>(n % 3);
            put(facts[n].label, "Fact");
            put(facts[n].value, n % 7 == 0 ? "" : "123");
        }

        for (std::size_t n = 0; n < ranks.size(); ++n) {
            ranks[n].key = 700 + n;
            ranks[n].place = static_cast<int>(n + 1);
            put(ranks[n].name, "Ranked");
            put(ranks[n].score, "1200");
        }

        for (std::size_t n = 0; n < results.size(); ++n) {
            results[n].person = people[n];
            results[n].team = static_cast<int>(n % 2);
            results[n].won = results[n].team == 0;

            for (auto& cell : results[n].cells) {
                put(cell, "12");
            }
        }

        for (std::size_t n = 0; n < terms.size(); ++n) {
            put(terms[n].label, n < 2 ? "Time limit" : "Vehicles are on");
            put(terms[n].value, n < 2 ? "20 minutes" : "");
        }

        put(state.goal, "Take the nodes on the way to the enemy's base, then destroy its core.");
        state.terms = terms.data();
        state.term_count = static_cast<int>(terms.size());
        state.weapon_count = 8;
        state.weapons_on = 0x5B;

        for (int n = 0; n < state.weapon_count; ++n) {
            state.weapon_pictures[n] = 0x124 + n;
        }

        state.friends = friends.data();
        state.friend_count = static_cast<int>(friends.size());
        state.servers = servers.data();
        state.server_count = static_cast<int>(servers.size());
        state.games = games.data();
        state.game_count = static_cast<int>(games.size());
        state.filters = filters.data();
        state.filter_count = static_cast<int>(filters.size());
        state.rooms = rooms.data();
        state.room_count = static_cast<int>(rooms.size());
        state.people = people.data();
        state.people_count = static_cast<int>(people.size());
        state.recent = people.data();
        state.recent_count = 4;
        state.blocked = blocked.data();
        state.blocked_count = static_cast<int>(blocked.size());
        state.clan = friends.data();
        state.clan_count = 6;
        put(state.clan_name, "The Clan");
        put(state.clan_tag, "CLAN");
        put(state.clan_message, "Matches on Friday.");
        state.clan_leader = 1;
        state.lines = lines.data();
        state.line_count = static_cast<int>(lines.size());
        state.create = state.settings = options.data();
        state.create_count = state.setting_count = static_cast<int>(options.size());
        state.create_pages = state.setting_pages = state.fact_pages = pages.data();
        state.create_page_count = state.setting_page_count = state.fact_page_count = 3;
        state.facts = facts.data();
        state.fact_count = static_cast<int>(facts.size());
        state.ranks = ranks.data();
        state.rank_count = static_cast<int>(ranks.size());
        state.boards = boards.data();
        state.board_count = static_cast<int>(boards.size());
        state.results = results.data();
        state.result_count = static_cast<int>(results.size());
        state.result_heads[0] = "KILLS";
        state.result_heads[1] = "DEATHS";
        state.result_heads[2] = "NODES";
        state.skins = skins.data();
        state.skin_ids = skin_ids.data();
        state.skin_count = static_cast<int>(skins.size());
        state.reasons = reasons.data();
        state.reason_count = static_cast<int>(reasons.size());
        state.result_icons = 1;
        fill_campaign();
        put(state.create_map, "Outpost X12");
        put(state.create_mode, "Deathmatch");
        state.quick[0] = "Ready?";
        state.quick[1] = "Good game";

        openrac_front_match& match = state.match;

        match.host = match.can_start = match.can_ready = match.team_play = 1;
        match.teams = 2;
        match.players = match.most = 8;
        match.countdown = -1;
        put(match.name, "A room");
        put(match.map_name, "Hoven Gorge");
        put(match.mode_name, "Siege");
        put(match.team_names[0], "Blue");
        put(match.team_names[1], "Red");
    }

    // The campaign with others, which Deadlocked has.
    void fill_campaign() {
        openrac_front_coop& coop = state.coop;

        for (std::size_t n = 0; n < campaigns.size(); ++n) {
            openrac_front_coop_game& game = campaigns[n];

            game.key = 900 + n;
            game.ping = 40;
            game.difficulty = static_cast<int>(n % 5);
            game.players = 2;
            game.most = 4;
            put(game.host, "Host");
            put(game.planet.name, "Shaar");
            put(game.mission, "Return to the Deathbowl");
        }

        for (std::size_t n = 0; n < saves.size(); ++n) {
            saves[n].used = n != 3;
            put(saves[n].planet.name, "Kronos");
            put(saves[n].bolts, "148,250");
            put(saves[n].saved, "12/24/2026 21:40");
        }

        for (std::size_t n = 0; n < missions.size(); ++n) {
            missions[n].id = static_cast<int>(n);
            missions[n].stars = static_cast<int>(n % 6);
            missions[n].open = n < 5;
            put(missions[n].name, "Swamp Fever");
        }

        for (std::size_t n = 0; n < campaign_options.size(); ++n) {
            campaign_options[n].id = static_cast<int>(n);
            campaign_options[n].enabled = 1;
            put(campaign_options[n].label, n == 0 ? "DIFFICULTY" : "WHO MAY JOIN");
            put(campaign_options[n].value, "Gladiator");
            put(campaign_options[n].help, "What this option does.");
        }

        coop.offered = 1;
        coop.games = campaigns.data();
        coop.game_count = static_cast<int>(campaigns.size());
        coop.saves = saves.data();
        coop.save_count = static_cast<int>(saves.size());
        coop.missions = missions.data();
        coop.mission_count = static_cast<int>(missions.size());
        coop.options = campaign_options.data();
        coop.option_count = static_cast<int>(campaign_options.size());
        coop.difficulty = 2;
        std::ranges::fill(coop.difficulties, "Gladiator");
        put(coop.difficulty_about, "One of the finest gladiators.");
        put(coop.planet.name, "Shaar");
        put(coop.code, "K7RQ");
        put(coop.access, "Friends only");
    }
};

// Whether the look there is now has `screen`: the campaign with others is Deadlocked's alone.
bool exists(int screen) {
    return &look() == &kDeadlocked || screen < OPENRAC_FRONT_COOP
           || screen > OPENRAC_FRONT_COOP_STAGING;
}

// ---- A server's pages ----

// Returns the description `json`, which has to be a good one.
openrac::mpui::Description described(std::string_view json) {
    auto description = openrac::mpui::parse_description(json);

    if (!description) {
        std::printf("%s\n", description.error().message.c_str());
        CHECK(false);
        return {};
    }

    return *std::move(description);
}

constexpr std::string_view kEventPage = R"({"schema":3,"revision":1,"hide":["stats","quick_match"],
    "show":"event","screens":[
    {"id":"event","title":"Siege night","help":"Tonight.","on":["online","staging"],"items":[
      {"kind":"text","label":"Starts at eight","look":"heading"},
      {"kind":"choice","key":"map","label":"MAP","choices":["A","B","C"],"value":1,
       "action":"server:vote","help":"The next map."},
      {"kind":"toggle","key":"call","label":"CALL ME","action":"server:call"},
      {"kind":"number","key":"bolts","label":"BOLTS","low":0,"high":100,"step":10,"value":50,
       "action":"server:bet"},
      {"kind":"input","key":"team","label":"TEAM","most":12,"action":"server:team"},
      {"kind":"table","columns":[{"label":"WHO","width":60},{"width":40,"align":"right"}],
       "rows":[["Nick","12"],["Clank","9"]],"action":"server:who"},
      {"kind":"button","label":"RULES","action":"open:rules"},
      {"kind":"button","label":"GO","action":"game:find"}]},
    {"id":"rules","title":"Rules","items":[
      {"kind":"text","label":"Be kind","colour":"#7AE68C","align":"centre"},
      {"kind":"button","label":"OK","action":"back"}]}]})";

// The same page where nothing opens by itself.
std::string quiet_page() {
    std::string page(kEventPage);
    const std::string_view show = R"("show":"event",)";

    page.erase(page.find(show), show.size());

    return page;
}

// A page longer than any picture, with the longest texts it may hold.
std::string long_page() {
    const std::string words(40, 'W');
    std::string items = R"({"kind":"text","label":")" + words + words + words + "\"}";

    for (int n = 0; n < 40; ++n) {
        items += R"(,{"kind":"text","label":"Read this first","look":"small"})";
    }

    items += R"(,{"kind":"button","label":"WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW","action":"back",
        "help":"Leaves. WWWWWWWWWWWWWWWWWWWWWWWWWWWWWW WWWWWWWWWWWWWWWWWWWWWWWW WWWWWWWWWWWWWWWWWWWWWWWWW"})";

    return R"({"schema":3,"revision":9,"screens":[{"id":"long","title":")" + words
           + R"(","on":["online","find","create","lobby","staging","results"],"items":[)" + items
           + "]}]}";
}

// ---- Driving it ----

struct Session {
    World world;
    Recorder canvas;
    Front front;

    explicit Session(float width = kWideWidth) : canvas(width) {}

    // Draws a frame with `presses`, then lets them go for one.
    void press(std::uint32_t presses) {
        Input input;

        input.presses = input.held = presses;
        frame(input);
        frame();
    }

    // Opens `screen`; for a page of the server's the `longest`, or a short one.
    void open(int screen, bool longest = true) {
        if (screen == OPENRAC_FRONT_PAGE) {
            front.describe(described(longest ? long_page() : quiet_page()));
            front.open_page(0);
        } else {
            front.open(screen);
        }
    }

    void frame(const Input& input = {}) {
        canvas.start();
        front.frame(canvas, world.state, input);
        CHECK(canvas.broken == 0);
        CHECK(!canvas.clipped());
    }

    // Presses and lets go of the pointer at `place`.
    void click(Point place, Device device = Device::PLAYSTATION) {
        Input input;

        input.device = device;
        input.touch = device == Device::TOUCH;

        input.has_pointer = input.pointer_moved = true;
        input.pointer = place;
        frame(input);
        input.pointer_moved = false;
        input.pointer_down = input.pointer_pressed = true;
        frame(input);
        input.pointer_down = input.pointer_pressed = false;
        input.pointer_released = true;
        frame(input);
        frame();
    }

    // Returns the first waiting command of `kind`, and drops all of them.
    openrac_front_command find(int kind) {
        openrac_front_command found{};
        openrac_front_command next;

        while (front.take(next)) {
            if (next.kind == kind && found.kind == 0) {
                found = next;
            }
        }

        return found;
    }

    void drop() { find(OPENRAC_FRONT_DO_NOTHING); }
};

// The screens follow the game's stage, and the player's own place in the menu survives a match.
void test_the_screen_follows_the_stage() {
    Session session;

    session.world.state.stage = OPENRAC_FRONT_STAGE_NONE;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_CLOSED);
    CHECK(session.canvas.lines.empty());

    session.world.state.stage = OPENRAC_FRONT_STAGE_MENU;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
    CHECK(session.find(OPENRAC_FRONT_DO_OPENED).id == OPENRAC_FRONT_ONLINE);

    session.front.open(OPENRAC_FRONT_FIND);
    session.world.state.stage = OPENRAC_FRONT_STAGE_ROOM;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_STAGING);
    session.world.state.stage = OPENRAC_FRONT_STAGE_LOADING;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_MAP_LOADS);
    session.world.state.stage = OPENRAC_FRONT_STAGE_RESULTS;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_RESULTS);
    session.world.state.stage = OPENRAC_FRONT_STAGE_MENU;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_FIND);

    // A created game is not waiting to be created again.
    session.front.open(OPENRAC_FRONT_CREATE);
    session.world.state.stage = OPENRAC_FRONT_STAGE_ROOM;
    session.frame();
    session.world.state.stage = OPENRAC_FRONT_STAGE_MENU;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_FIND);
}

// Back closes one screen at a time and leaves online play only from the online menu.
void test_back() {
    Session session;

    session.frame();
    session.front.open(OPENRAC_FRONT_FRIENDS);
    session.frame();
    session.drop();
    session.press(PRESS_BACK);
    CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
    CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_ONLINE).kind == 0);
    session.press(PRESS_BACK);
    CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_ONLINE).kind == OPENRAC_FRONT_DO_LEAVE_ONLINE);
}

// A failed login leaves no lobby under Servers. Login restores the online home.
void test_back_without_a_server() {
    Session session;

    session.frame();
    session.front.open(OPENRAC_FRONT_CREATE);
    session.world.state.stage = OPENRAC_FRONT_STAGE_SERVERS;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_SERVERS);
    session.drop();
    session.press(PRESS_BACK);
    CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_ONLINE).kind == OPENRAC_FRONT_DO_LEAVE_ONLINE);

    session.world.state.stage = OPENRAC_FRONT_STAGE_MENU;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
}

// A room is left only after a yes, and the question starts on "NO".
void test_leaving_a_room_is_asked() {
    Session session;

    session.world.state.stage = OPENRAC_FRONT_STAGE_ROOM;
    session.frame();
    session.press(PRESS_BACK);
    CHECK(session.canvas.shows("Do you want to leave this game?"));
    session.press(PRESS_ACCEPT);
    CHECK(!session.front.popup_open());
    CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_GAME).kind == 0);

    session.press(PRESS_BACK);
    session.press(PRESS_LEFT);
    session.press(PRESS_ACCEPT);
    CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_GAME).kind == OPENRAC_FRONT_DO_LEAVE_GAME);
}

// The game's message covers the screen until it is answered, once.
void test_a_notice_is_answered_once() {
    Session session;
    openrac_front_notice& notice = session.world.state.notice;

    notice.id = 7;
    notice.kind = OPENRAC_FRONT_NOTICE_ERROR;
    put(notice.title, "GAME FULL");
    put(notice.text, "This game has no free seat.");
    put(notice.accept, "OK");
    session.frame();
    session.frame();
    CHECK(session.canvas.shows("This game has no free seat."));
    session.drop();
    session.press(PRESS_ACCEPT);
    const openrac_front_command answer = session.find(OPENRAC_FRONT_DO_ANSWER_NOTICE);

    CHECK(answer.id == 7 && answer.value == 1);
    // The game takes a few frames to drop the message: a second press must not answer it again.
    session.press(PRESS_ACCEPT);
    CHECK(!session.canvas.shows("This game has no free seat."));
    CHECK(session.find(OPENRAC_FRONT_DO_ANSWER_NOTICE).kind == 0);

    // A question answered with Back is a no.
    notice.id = 8;
    put(notice.cancel, "NO");
    session.frame();
    session.press(PRESS_BACK);
    const openrac_front_command no = session.find(OPENRAC_FRONT_DO_ANSWER_NOTICE);

    CHECK(no.id == 8 && no.kind == OPENRAC_FRONT_DO_ANSWER_NOTICE && no.value == 0);
}

// A wait without buttons takes no press, and nothing below it does either.
void test_a_wait_blocks_the_screen() {
    Session session;

    session.world.state.notice.id = 3;
    session.world.state.notice.kind = OPENRAC_FRONT_NOTICE_BUSY;
    put(session.world.state.notice.text, "Joining the game");
    session.frame();
    session.frame();
    session.drop();
    session.press(PRESS_ACCEPT);
    session.press(PRESS_BACK);
    openrac_front_command left;

    CHECK(!session.front.take(left));
    CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
}

// The microphone opens while the button is held, closes with it, and only where talking works.
void test_push_to_talk() {
    Session session;

    session.frame();
    session.drop();
    Input held;

    held.held = PRESS_L2;
    session.frame(held);
    session.frame(held);
    openrac_front_command command;

    CHECK(
        session.front.take(command) && command.kind == OPENRAC_FRONT_DO_TALK && command.value == 1
    );
    CHECK(!session.front.take(command));
    session.world.state.can_talk = 0;
    session.frame(held);
    CHECK(
        session.front.take(command) && command.kind == OPENRAC_FRONT_DO_TALK && command.value == 0
    );
}

// With voice chat switched off the talk button offers to switch it on, where people talk.
void test_the_talk_button_turns_voice_on() {
    Session session;

    session.world.state.can_talk = 0;
    session.world.state.voice_off = 1;
    session.frame();
    session.press(PRESS_L2);
    CHECK(!session.front.popup_open());
    session.front.open(OPENRAC_FRONT_LOBBY);
    session.frame();
    CHECK(session.canvas.shows("TURN ON VOICE") && !session.canvas.shows("HOLD TO TALK"));
    session.press(PRESS_L2);
    CHECK(session.canvas.shows("Voice chat is off."));
    session.drop();
    session.press(PRESS_LEFT);
    session.press(PRESS_ACCEPT);
    CHECK(session.find(OPENRAC_FRONT_DO_VOICE_ON).kind == OPENRAC_FRONT_DO_VOICE_ON);
    CHECK(!session.front.popup_open());
}

// A prompt names a key, and that key makes the press the prompt stands for.
void test_the_keyboards_keys() {
    for (std::size_t n = 0; n < kMenuKeys.size(); ++n) {
        CHECK(key_press(kMenuKeys[n].usage) == kMenuKeys[n].press);

        for (std::size_t other = 0; other < n; ++other) {
            CHECK(kMenuKeys[other].usage != kMenuKeys[n].usage);
        }
    }

    for (const std::uint32_t press :
         {PRESS_ACCEPT,
          PRESS_BACK,
          PRESS_SQUARE,
          PRESS_CIRCLE,
          PRESS_L1,
          PRESS_R1,
          PRESS_L2,
          PRESS_R2,
          PRESS_START,
          PRESS_SELECT,
          PRESS_CHAT}) {
        CHECK(*key_name(press) != 0);
    }

    CHECK(key_press(0x3A) == 0);
}

// Holding L2 to talk leaves the chat where it is; R2 then looks back and returns to the newest.
void test_talking_leaves_the_chat() {
    Session session;
    std::vector<openrac_front_line> lines(80);

    for (std::size_t n = 0; n < lines.size(); ++n) {
        lines[n].id = n + 1;
        put(lines[n].name, "Nova");
        put(lines[n].text, "A line of chat");
    }

    session.world.state.lines = lines.data();
    session.world.state.line_count = static_cast<int>(lines.size());
    session.world.state.can_talk = 1;
    session.frame();
    session.front.open(OPENRAC_FRONT_LOBBY);
    session.frame();
    session.frame();
    session.press(PRESS_L2);
    CHECK(session.front.memory().chat_scroll == 0.0f);
    session.press(PRESS_R2);
    CHECK(session.front.memory().chat_scroll > 0.0f);

    for (int n = 0; n < 40 && session.front.memory().chat_scroll > 0.0f; ++n) {
        session.press(PRESS_R2);
    }

    CHECK(session.front.memory().chat_scroll == 0.0f);
}

// At 4:3 the chat is a popup: with a keyboard the chat key opens it ready to type in.
void test_the_chat_key_starts_typing() {
    for (const int stage : {OPENRAC_FRONT_STAGE_ROOM, OPENRAC_FRONT_STAGE_RESULTS}) {
        Session session(kNarrowWidth);

        session.world.state.stage = stage;
        session.world.state.can_chat = 1;
        session.frame();
        Input input;

        input.device = Device::KEYBOARD;
        input.has_keyboard = true;
        input.presses = input.held = PRESS_CHAT;
        session.frame(input);
        input.presses = input.held = 0;
        session.frame(input);
        CHECK(session.front.editing());
        input.typed = "hi";
        session.frame(input);
        CHECK(session.front.memory().draft == "hi");
    }

    // A pad opens it to choose from. Deadlocked's page has the entry on it, and a pad's keys.
    Session session(kNarrowWidth);

    session.world.state.stage = OPENRAC_FRONT_STAGE_ROOM;
    session.world.state.can_chat = 1;
    session.frame();
    session.press(PRESS_CHAT);
    CHECK(session.front.editing() == (&look() == &kDeadlocked));
}

// The map's name and the mode's never lie over each other.
void test_a_maps_two_names() {
    // Deadlocked's narrow page has them in the options alone.
    Session session(&look() == &kDeadlocked ? kWideWidth : kNarrowWidth);

    put(session.world.state.create_map, "Bakisi Isles");
    put(session.world.state.create_mode, "Capture the Flag");
    session.frame();
    session.front.open(OPENRAC_FRONT_CREATE);
    session.frame();
    const auto& lines = session.canvas.lines;
    const auto map = std::ranges::find(lines, "Bakisi Isles", &Recorder::Line::text);
    const auto mode = std::ranges::find(lines, "Capture the Flag", &Recorder::Line::text);

    CHECK(map != lines.end() && mode != lines.end());
    CHECK(map->at.x + map->wide <= mode->at.x || std::abs(map->at.y - mode->at.y) > 10.0f);
}

// Opens the card of the person `n` of the room.
void open_card(Session& session, std::size_t n) {
    session.world.state.stage = OPENRAC_FRONT_STAGE_ROOM;
    session.frame();
    session.front.show_person(session.world.people[n]);
    session.frame();
    session.frame();
    session.drop();
}

// The long version of a player's own build stands beside its label, not over it.
void test_a_long_version_keeps_its_label() {
    Session session;

    put(session.world.people[3].version, "v2.0 (c4606f6, custom)");
    open_card(session, 3);
    float label_end = 0.0f, value_start = 0.0f;

    for (const Recorder::Line& line : session.canvas.lines) {
        if (line.text == "Version") {
            label_end = line.at.x + line.wide;
        } else if (line.text.starts_with("v2.0")) {
            value_start = line.at.x;
        }
    }

    // Deadlocked's larger text leaves it no room for the label.
    CHECK(value_start > label_end && (label_end > 0.0f || &look() == &kDeadlocked));
}

// An admin's powers show only on whom they work, and none is used without a second step.
void test_an_admins_powers() {
    Session session;

    open_card(session, 3);
    CHECK(
        session.canvas.shows("REPORT") && !session.canvas.shows("KICK")
        && !session.canvas.shows("BAN")
    );

    Session admin;

    open_card(admin, 2);
    CHECK(admin.canvas.shows("KICK") && admin.canvas.shows("BAN"));

    // Across to the powers, down through all of them: whatever is chosen asks first.
    for (int n = 0; n < 5; ++n) {
        Session one;

        open_card(one, 2);
        one.press(PRESS_RIGHT);

        for (int down = 0; down < n; ++down) {
            one.press(PRESS_DOWN);
        }

        one.press(PRESS_ACCEPT);
        CHECK(one.find(OPENRAC_FRONT_DO_ADMIN).kind == 0);
        CHECK(one.front.popup_open());
    }
}

// Every admin's act tells the player why, and a length only where the act has one.
void test_an_admins_act_has_a_reason() {
    struct Act {
        int power;
        bool timed;
    };

    for (const bool game_mutes : {false, true}) {
        for (const Act act :
             {Act{OPENRAC_FRONT_POWER_KICK, false},
              Act{OPENRAC_FRONT_POWER_RENAME, false},
              Act{OPENRAC_FRONT_POWER_MUTE_CHAT, !game_mutes},
              Act{OPENRAC_FRONT_POWER_MUTE_VOICE, !game_mutes},
              Act{OPENRAC_FRONT_POWER_BAN, true}}) {
            Session session;

            session.world.state.game_mutes = game_mutes ? 1 : 0;
            open_card(session, 2);
            session.front.close_popup();
            session.front.memory().power = act.power;
            session.front.memory().minutes = 1;
            session.front.show(Popup::PENALTY);
            session.frame();
            session.frame();
            CHECK(session.canvas.shows("Cheating"));
            CHECK(session.canvas.shows("1 hour") == act.timed);
            session.drop();
            session.press(PRESS_RIGHT);

            for (int n = 0; n < (act.timed ? 3 : 2); ++n) {
                session.press(PRESS_DOWN);
            }

            session.press(PRESS_ACCEPT);
            const openrac_front_command sent = session.find(OPENRAC_FRONT_DO_ADMIN);

            CHECK(sent.id == act.power && sent.key == session.world.people[2].key);
            CHECK(std::string_view(sent.text) == "Spam");
            CHECK(sent.value == (act.timed ? 60 : 0));
            CHECK(!session.front.popup_open());
        }
    }
}

// A moderator's bans end within a week, and the card says who is one.
void test_a_moderator_bans_for_a_week_at_most() {
    Session session;

    session.world.state.penalty_limit = 10'080;
    session.world.people[2].flags |= OPENRAC_FRONT_MODERATOR;
    open_card(session, 2);
    CHECK(session.canvas.shows("Moderator"));
    session.front.close_popup();
    session.front.memory().power = OPENRAC_FRONT_POWER_BAN;
    session.front.memory().minutes = 5;  // For ever, left over from a time as an admin.
    session.front.show(Popup::PENALTY);
    session.frame();
    session.frame();
    CHECK(session.canvas.shows("1 week"));
    session.press(PRESS_DOWN);
    session.drop();
    session.press(PRESS_RIGHT);
    session.frame();
    CHECK(session.canvas.shows("10 minutes"));
    session.press(PRESS_LEFT);
    session.frame();
    CHECK(session.canvas.shows("1 week"));
}

// A player who cannot talk reads why, where the way to talk would stand.
void test_voice_trouble_is_said() {
    for (const int stage : {OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_STAGE_ROOM}) {
        Session session;

        session.world.state.stage = stage;
        session.frame();

        if (stage == OPENRAC_FRONT_STAGE_MENU) {
            session.front.open(OPENRAC_FRONT_LOBBY);
            session.frame();
            CHECK(session.canvas.shows("HOLD TO TALK"));
        }

        put(session.world.state.voice_trouble, "Voice is blocked on this network");
        session.frame();
        CHECK(session.canvas.shows("Voice is blocked on this network"));
        CHECK(!session.canvas.shows("HOLD TO TALK"));
    }
}

// Two players of one name are told apart by their tag, and a card shows its owner's build.
void test_names_carry_their_tag() {
    Session session;

    session.world.friends[0].platform = OPENRAC_FRONT_OTHER_PLATFORM;
    put(session.world.friends[0].platform_name, "FreeBSD");
    session.frame();
    session.front.open(OPENRAC_FRONT_FRIENDS);
    session.frame();
    session.frame();
    CHECK(session.canvas.shows("#7F3A") && session.canvas.shows("FRE"));
    // Compare with the very same row when the player gave no platform name.
    const int named = session.canvas.unknown;

    if (!named) {
        std::fprintf(stderr, "Named platform shows initials without a question mark.\n");
    }

    put(session.world.friends[0].platform_name, "");
    session.frame();
    CHECK(session.canvas.unknown > 0 && session.canvas.unknown >= named);
    CHECK(!session.canvas.shows("FRE"));

    Session card;

    put(card.world.people[3].version, "1.24.0 (9f3a1c2)");
    open_card(card, 3);
    CHECK(card.canvas.shows("1.24.0 (9f3a1c2)"));
}

// The host maps an away session to the loading flag until the same player returns.
void test_away_mark() {
    Session session;

    session.world.state.stage = OPENRAC_FRONT_STAGE_ROOM;
    session.frame();
    session.frame();
    const int present = session.canvas.hourglasses;
    auto& flags = session.world.people[2].flags;

    flags |= OPENRAC_FRONT_LOADING;
    session.frame();
    CHECK(session.canvas.hourglasses > present && session.canvas.shows("Player3"));
    flags &= ~static_cast<std::uint32_t>(OPENRAC_FRONT_LOADING);
    session.frame();
    CHECK(session.canvas.hourglasses == present && session.canvas.shows("Player3"));
}

// A report stays on its server until the player says otherwise.
void test_a_report_is_shared_only_when_asked() {
    for (const bool share : {false, true}) {
        Session session;

        put(session.world.state.report_issuer, "OpenRAC");
        open_card(session, 3);
        session.front.close_popup();
        session.front.show(Popup::REPORT);
        session.frame();
        session.frame();
        CHECK(session.canvas.shows("ALSO SEND TO OPENRAC"));
        session.drop();
        session.press(PRESS_DOWN);
        session.press(PRESS_ACCEPT);
        session.press(PRESS_DOWN);

        if (share) {
            session.press(PRESS_ACCEPT);
        }

        session.press(PRESS_DOWN);
        session.press(PRESS_DOWN);
        session.press(PRESS_ACCEPT);
        const openrac_front_command sent = session.find(OPENRAC_FRONT_DO_REPORT);

        CHECK(sent.kind == OPENRAC_FRONT_DO_REPORT && sent.id == 1);
        CHECK(sent.value == (share ? 1 : 0));
    }

    // Nobody else to tell: no such choice.
    Session alone;

    open_card(alone, 3);
    alone.front.close_popup();
    alone.front.show(Popup::REPORT);
    alone.frame();
    alone.frame();
    CHECK(!alone.canvas.shows("ALSO SEND TO"));
}

// The picture of a new game's map carries the map's and the mode's name.
void test_a_new_game_names_its_map() {
    Session session;

    session.frame();
    session.front.open(OPENRAC_FRONT_CREATE);
    session.frame();
    session.frame();
    CHECK(session.canvas.shows("Outpost X12") && session.canvas.shows("Deathmatch"));

    // The row must mask even a value supplied in clear by a game.
    session.world.options[0].kind = OPENRAC_FRONT_OPTION_SECRET;
    put(session.world.options[0].value, "sample");
    session.frame();
    CHECK(session.canvas.shows("****") && !session.canvas.shows("sample"));
}

// A text asked for goes out with the command it was asked for.
void test_a_prompt_sends_its_text() {
    Session session;

    session.frame();
    openrac_front_command then{};

    then.kind = OPENRAC_FRONT_DO_WHISPER;
    then.key = 42;
    session.front.ask("WHISPER", "To Player2.", then, false, 5);
    session.frame();
    session.drop();
    Input input;

    input.has_keyboard = true;
    input.device = Device::KEYBOARD;
    session.frame(input);
    CHECK(session.front.editing());
    input.typed = "h\xC3\xA9llo there";  // Cut to five characters, not five bytes.
    session.frame(input);
    input.typed.clear();
    input.edits = EDIT_ENTER;
    session.frame(input);
    const openrac_front_command sent = session.find(OPENRAC_FRONT_DO_WHISPER);

    CHECK(sent.key == 42);
    CHECK(std::string_view(sent.text) == "h\xC3\xA9llo");
    CHECK(!session.front.popup_open() && !session.front.editing());
}

// An invitation can be answered from any screen of the menu, and only once.
void test_an_invitation_is_answered_anywhere() {
    Session session;
    openrac_front_invitation& invitation = session.world.state.invitation;

    invitation.id = 9;
    put(invitation.from, "Nova");
    put(invitation.text, "Hoven Gorge, Siege, 6/8");
    session.frame();
    session.front.open(OPENRAC_FRONT_STATS);
    session.frame();
    session.frame();
    CHECK(session.canvas.shows("Nova invites you"));

    // Back keeps it for later.
    session.press(PRESS_SELECT);
    CHECK(session.front.popup_open());
    session.drop();
    session.press(PRESS_BACK);
    CHECK(!session.front.popup_open() && session.front.screen() == OPENRAC_FRONT_STATS);
    CHECK(session.find(OPENRAC_FRONT_DO_ANSWER_INVITE).kind == 0);
    CHECK(session.canvas.shows("Nova invites you"));

    session.press(PRESS_SELECT);
    session.press(PRESS_RIGHT);
    session.press(PRESS_ACCEPT);
    const openrac_front_command no = session.find(OPENRAC_FRONT_DO_ANSWER_INVITE);

    CHECK(no.kind == OPENRAC_FRONT_DO_ANSWER_INVITE && no.id == 9 && no.value == 0);
    CHECK(!session.front.popup_open() && !session.canvas.shows("Nova invites you"));
    session.press(PRESS_SELECT);
    CHECK(!session.front.popup_open());

    // The online menu answers a new one with a single press.
    invitation.id = 10;
    session.press(PRESS_BACK);
    session.drop();
    session.press(PRESS_R1);
    const openrac_front_command yes = session.find(OPENRAC_FRONT_DO_ANSWER_INVITE);

    CHECK(yes.id == 10 && yes.value == 1);

    // One taken back closes its box.
    invitation.id = 11;
    session.front.open(OPENRAC_FRONT_STATS);
    session.frame();
    session.press(PRESS_SELECT);
    CHECK(session.front.popup_open());
    invitation.id = 0;
    session.frame();
    session.frame();
    CHECK(!session.front.popup_open());
}

// The clan page answers an invitation to a clan by itself, and a clan's list tells members from
// those who were only asked.
void test_the_clan_page() {
    Session session;
    openrac_front_state& state = session.world.state;

    state.social = 1;
    state.clan_name[0] = 0;
    state.clan_count = 0;
    state.invitation.id = 12;
    state.invitation.clan = 1;
    put(state.invitation.from, "Nova");
    put(state.invitation.text, "to the clan Galaxy Rangers");
    session.frame();
    session.front.open(OPENRAC_FRONT_CLAN);
    session.frame();
    CHECK(session.canvas.shows("JOIN CLAN") && session.canvas.shows("DECLINE"));
    session.drop();
    session.press(PRESS_ACCEPT);
    const openrac_front_command yes = session.find(OPENRAC_FRONT_DO_ANSWER_INVITE);

    CHECK(yes.id == 12 && yes.value == 1);
    CHECK(!session.canvas.shows("JOIN CLAN") && session.canvas.shows("NO CLAN YET"));

    // An invitation to a game is not the clan page's.
    state.invitation.id = 13;
    state.invitation.clan = 0;
    session.frame();
    CHECK(!session.canvas.shows("JOIN CLAN"));

    Session clan;

    clan.world.state.clan_count = 3;
    clan.world.friends[2].flags = OPENRAC_FRONT_INVITED | OPENRAC_FRONT_ONLINE_NOW;
    clan.frame();
    clan.front.open(OPENRAC_FRONT_CLAN);
    clan.frame();
    CHECK(clan.canvas.shows("Invited"));
}

// Only the clan's leader hands the clan over or removes a member, and is asked first.
void test_a_leaders_card() {
    for (const int leader : {0, 1}) {
        Session session;
        openrac_front_state& state = session.world.state;

        state.clan_leader = leader;
        session.world.friends[0].flags = OPENRAC_FRONT_IS_FRIEND | OPENRAC_FRONT_ONLINE_NOW;
        session.frame();
        session.front.open(OPENRAC_FRONT_CLAN);
        session.frame();
        session.front.show_person(session.world.friends[0]);
        session.frame();
        session.frame();
        CHECK(session.canvas.shows("MAKE CLAN LEADER") == (leader != 0));
        CHECK(session.canvas.shows("REMOVE FROM CLAN") == (leader != 0));
    }

    // A player outside the clan can be asked in, unless they are blocked.
    for (const std::uint32_t blocked : {0u, static_cast<std::uint32_t>(OPENRAC_FRONT_BLOCKED)}) {
        Session session;
        openrac_front_person& stranger = session.world.friends[0];

        session.world.state.clan_leader = 1;
        session.world.state.clan_count = 0;
        stranger.clan[0] = 0;
        stranger.flags = OPENRAC_FRONT_ONLINE_NOW | blocked;
        session.frame();
        session.front.open(OPENRAC_FRONT_CLAN);
        session.frame();
        session.front.show_person(stranger);
        session.frame();
        session.frame();
        CHECK(session.canvas.shows("INVITE TO CLAN") == (blocked == 0));
    }
}

// The ranking steps through the server's boards, both ways round.
void test_the_ranking_changes_its_board() {
    Session session;

    session.frame();
    session.front.memory().stat_tab = 3;
    session.front.open(OPENRAC_FRONT_STATS);
    session.frame();
    session.frame();
    CHECK(session.canvas.shows("OVERALL") && session.canvas.shows("PLAYER"));
    session.drop();
    session.press(PRESS_LEFT);
    const openrac_front_command last = session.find(OPENRAC_FRONT_DO_RANKS);

    CHECK(last.kind == OPENRAC_FRONT_DO_RANKS && last.id == 4 && last.value == 1);
    session.press(PRESS_RIGHT);
    CHECK(session.find(OPENRAC_FRONT_DO_RANKS).id == 1);
    session.world.state.board = 2;
    session.frame();
    CHECK(session.canvas.shows("CLANS") && !session.canvas.shows("PLAYER"));
}

// A welcome longer than its line slides, and never leaves its own box.
void test_a_long_welcome_slides() {
    Session session(kNarrowWidth);
    std::string text = "Welcome.";

    while (text.size() < 200) {
        text += " Be kind to each other.";
    }

    put(session.world.state.motd, text);
    session.frame();
    const auto place = [&]() {
        for (const Recorder::Line& line : session.canvas.lines) {
            if (line.text.starts_with("Welcome.")) {
                return line.at.x;
            }
        }

        return -10'000.0f;
    };
    const float start = place();
    float least = start;

    for (int n = 0; n < 60 * 40; ++n) {
        session.frame();
        least = std::min(least, place());
    }

    CHECK(start > 0.0f && least < start - 50.0f && least > -10'000.0f);
}

// Under a server's own words stands a line of the game's that the server cannot change.
void test_a_servers_message_asks_for_no_words() {
    constexpr const char* kNote = "No server needs your code. Type it only under PROFILE.";
    Session session;

    session.frame();
    Point place{};

    for (const Recorder::Line& line : session.canvas.lines) {
        if (line.text.starts_with("Welcome.")) {
            place = line.at;
        }
    }

    session.click(place);
    CHECK(session.front.popup_open());
    session.frame();
    CHECK(session.canvas.shows(kNote));
    session.press(PRESS_BACK);
    session.front.confirm("LEAVE GAME", "Really?", {});
    session.frame();
    CHECK(!session.canvas.shows(kNote));
}

// A text longer than a command's field is cut between whole characters.
void test_a_long_text_is_cut_whole() {
    Session session;
    std::string text = "x";

    while (text.size() < 300) {
        text += "\xC3\xA9";
    }

    session.front.send(OPENRAC_FRONT_DO_SAY, 0, 0, 0, text);
    const openrac_front_command sent = session.find(OPENRAC_FRONT_DO_SAY);

    CHECK(std::string_view(sent.text) == std::string_view(text).substr(0, 255));

    session.front.send(OPENRAC_FRONT_DO_SAY, 0, 0, 0, "x" + text);
    const openrac_front_command cut = session.find(OPENRAC_FRONT_DO_SAY);

    CHECK(std::string_view(cut.text).size() == 254);
}

// LOADING says what the match is about and leaves no way out of it.
// A page opens by itself once, its controls tell the server what was set when it stands still, and
// its buttons lead on.
void test_a_servers_page() {
    Session session;

    session.world.state.stage = OPENRAC_FRONT_STAGE_MENU;
    session.frame();
    session.front.describe(described(kEventPage));
    session.frame();
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_PAGE);
    CHECK(session.canvas.shows("SIEGE NIGHT") && session.canvas.shows("Starts at eight"));
    CHECK(session.canvas.shows("The next map.") && session.canvas.shows("Clank"));
    session.drop();

    // Two steps in a row are one vote, sent when the choice stands still.
    session.press(PRESS_RIGHT);
    session.press(PRESS_RIGHT);
    CHECK(session.find(OPENRAC_FRONT_DO_SERVER).kind == 0);

    for (int n = 0; n < 60; ++n) {
        session.frame();
    }

    openrac_front_command sent = session.find(OPENRAC_FRONT_DO_SERVER);

    CHECK(std::string_view(sent.name) == "vote" && sent.value == 0);
    CHECK(session.canvas.shows("A"));

    // A switch, then a button: the switch goes first.
    session.press(PRESS_DOWN);
    session.press(PRESS_ACCEPT);
    session.press(PRESS_DOWN);
    session.press(PRESS_LEFT);

    for (int n = 0; n < 4; ++n) {
        session.press(PRESS_DOWN);
    }

    session.press(PRESS_UP);
    session.press(PRESS_ACCEPT);
    session.frame();
    std::vector<std::string> names;
    int bet = 0;
    int who = -1;
    openrac_front_command each;

    while (session.front.take(each)) {
        if (each.kind == OPENRAC_FRONT_DO_SERVER) {
            names.emplace_back(each.name);
            bet = names.back() == "bet" ? each.value : bet;
            who = names.back() == "who" ? each.value : who;
        }
    }

    CHECK((names == std::vector<std::string>{"call", "bet", "who"}));
    CHECK(bet == 40 && who == 1);

    // The rules open over the page, and both ways back lead to it.
    session.press(PRESS_DOWN);
    session.press(PRESS_ACCEPT);
    session.frame();
    CHECK(session.canvas.shows("RULES") && session.canvas.shows("Be kind"));
    session.press(PRESS_ACCEPT);
    session.frame();
    CHECK(session.canvas.shows("SIEGE NIGHT"));
    session.press(PRESS_DOWN);
    session.press(PRESS_ACCEPT);
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_FIND);
    session.press(PRESS_BACK);
    session.press(PRESS_BACK);
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);

    // The menu offers the page and leaves out what the server hides.
    CHECK(session.canvas.shows("SIEGE NIGHT") && session.canvas.shows("FIND GAME"));
    CHECK(!session.canvas.shows("STATS") && !session.canvas.shows("QUICK MATCH"));

    // The same revision again opens nothing; the next one does.
    session.front.describe(described(kEventPage));
    session.frame();
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
    std::string next(kEventPage);

    next.replace(next.find("\"revision\":1"), 12, "\"revision\":2");
    session.front.describe(described(next));
    session.frame();
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_PAGE);

    // A page that is gone from the next description closes.
    session.front.describe(described(R"({"schema":3,"revision":3})"));
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
}

// A new description shows its own values, and leaves the player's where it gives none. So a server
// can send everyone in a room the same page.
void test_a_page_keeps_what_the_player_set() {
    const auto page = [](std::string_view vote, std::string_view votes) {
        return described(
            R"({"schema":3,"show":"v","screens":[{"id":"v","title":"V","items":[
              {"kind":"choice","key":"map","label":"MAP","choices":["Red","Blue"],)"
            + std::string(vote) + R"("action":"server:vote"},
              {"kind":"text","label":")"
            + std::string(votes) + R"( votes"}]}]})"
        );
    };
    Session session;
    session.world.state.stage = OPENRAC_FRONT_STAGE_MENU;
    session.frame();
    session.front.describe(page("", "no"));
    session.frame();
    session.frame();
    session.press(PRESS_RIGHT);

    for (int n = 0; n < 60; ++n) {
        session.frame();
    }

    CHECK(session.find(OPENRAC_FRONT_DO_SERVER).value == 1);
    session.front.describe(page("", "two"));
    session.frame();
    CHECK(session.canvas.shows("Blue") && session.canvas.shows("two votes"));
    session.front.describe(page(R"("value":0,)", "three"));
    session.frame();
    CHECK(session.canvas.shows("Red") && session.canvas.shows("three votes"));
}

// What is typed goes with its action, and the page shows it.
void test_a_servers_page_takes_text() {
    Session session;

    session.world.state.stage = OPENRAC_FRONT_STAGE_MENU;
    session.frame();
    session.front.describe(described(R"({"schema":3,"show":"form","screens":[
        {"id":"form","title":"Form","items":[
          {"kind":"input","key":"team","label":"TEAM","most":12,"action":"server:team"}]}]})"));
    session.frame();
    session.frame();
    session.press(PRESS_ACCEPT);
    session.frame();
    CHECK(session.canvas.shows("Never type a password"));
    Input typing;

    typing.typed = "Fireflies";
    typing.has_keyboard = true;
    session.frame(typing);
    typing = {};
    typing.edits = EDIT_ENTER;
    session.frame(typing);
    session.frame();
    const openrac_front_command sent = session.find(OPENRAC_FRONT_DO_SERVER);

    CHECK(std::string_view(sent.name) == "team");
    CHECK(std::string_view(sent.text) == "Fireflies");
    CHECK(session.canvas.shows("Fireflies"));
}

// A room offers its page on Select, and the page goes when the match starts.
void test_a_servers_page_in_a_room() {
    Session session;

    session.world.state.stage = OPENRAC_FRONT_STAGE_ROOM;
    session.front.describe(described(quiet_page()));
    session.frame();
    session.press(PRESS_SELECT);
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_PAGE);
    session.world.state.stage = OPENRAC_FRONT_STAGE_LOADING;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_MAP_LOADS);

    // The buttons an older description adds to the game's own screens are a page too.
    session.world.state.stage = OPENRAC_FRONT_STAGE_ROOM;
    session.front.describe(described(R"({"schema":1,"screens":[
        {"id":"staging","columns":[{"field":"name","width":100}],"items":[
          {"kind":"table","key":"players","action":"game:select"},
          {"kind":"button","label":"READY UP","action":"game:ready"}]}]})"));
    session.world.state.match.can_ready = 1;
    session.frame();
    session.press(PRESS_SELECT);
    session.frame();
    CHECK(session.canvas.shows("READY UP"));
    session.drop();
    session.press(PRESS_ACCEPT);
    CHECK(session.find(OPENRAC_FRONT_DO_READY).kind != 0);
}

void test_loading() {
    for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
        Session session(width);

        session.world.state.stage = OPENRAC_FRONT_STAGE_ROOM;
        session.frame();
        session.world.state.stage = OPENRAC_FRONT_STAGE_LOADING;
        session.frame();
        CHECK(session.canvas.shows("Hoven Gorge"));
        CHECK(session.canvas.shows("Time limit"));
        CHECK(session.canvas.shows("20 minutes"));
        CHECK(session.canvas.shows("Vehicles are on"));
        session.drop();

        for (int press = 0; press < 21; ++press) {
            session.press(1u << press);
            CHECK(session.front.screen() == OPENRAC_FRONT_MAP_LOADS);
            CHECK(!session.front.popup_open());
        }

        // The room comes back when the match does not start after all.
        session.world.state.stage = OPENRAC_FRONT_STAGE_ROOM;
        session.frame();
        CHECK(session.front.screen() == OPENRAC_FRONT_STAGING);
    }
}

// ---- Local play ----

// Makes `world` a local game on this console with `players` of its two seats taken.
void make_local(World& world, int players) {
    static constexpr std::array<const char*, 2> kProfiles{"WWWWWWWWWWWWWWW", "Second"};

    openrac_front_state& state = world.state;
    const int stage = state.stage;
    const openrac_front_state full = state;

    // Only what the disc's local play knows is told.
    state = {};
    state.stage = stage;
    state.local = 1;
    state.create = full.create;
    state.create_count = full.create_count;
    state.create_pages = full.create_pages;
    state.create_page_count = full.create_page_count;
    state.skins = full.skins;
    state.skin_ids = full.skin_ids;
    state.skin_count = full.skin_count;
    state.results = full.results;
    state.result_count = 2;
    state.result_heads[0] = "KILLS";
    state.profiles = kProfiles.data();
    state.profile_count = static_cast<int>(kProfiles.size());
    state.people = full.people;
    state.people_count = players;
    state.match.host = state.match.can_start = 1;
    state.match.players = players;
    state.match.most = 2;
    state.match.team_play = 1;
    state.match.teams = 8;
    put(state.match.name, "Local Play");

    for (int n = 0; n < players; ++n) {
        openrac_front_person& person = world.people[static_cast<std::size_t>(n)];

        person.flags = OPENRAC_FRONT_SELF | OPENRAC_FRONT_READY;
        person.flags |= n == 1 ? OPENRAC_FRONT_SECOND_SEAT : 0;
        person.platform = OPENRAC_FRONT_NO_CARD;
        person.profile = -1;
    }
}

// Local play stands on CREATE GAME, and what needs a server is not offered.
void test_local_play() {
    Session session(kWideWidth);
    openrac_front_state& state = session.world.state;

    make_local(session.world, 1);
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_CREATE);
    session.drop();
    session.press(PRESS_CIRCLE);
    CHECK(session.find(OPENRAC_FRONT_DO_CREATE_GAME).kind == OPENRAC_FRONT_DO_CREATE_GAME);

    state.stage = OPENRAC_FRONT_STAGE_ROOM;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_STAGING);
    session.frame();
    CHECK(session.canvas.shows("START GAME"));
    CHECK(session.canvas.shows("A second player can join"));
    CHECK(!session.canvas.shows("INVITE PLAYER"));
    CHECK(!session.canvas.shows("CHAT"));
    CHECK(!session.canvas.shows("Host:"));

    // The game asks itself whether to leave.
    session.drop();
    session.press(PRESS_BACK);
    CHECK(!session.front.popup_open());
    CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_GAME).kind == OPENRAC_FRONT_DO_LEAVE_GAME);

    state.stage = OPENRAC_FRONT_STAGE_RESULTS;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_RESULTS);
    session.drop();
    session.press(PRESS_CIRCLE);
    CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_GAME).kind == OPENRAC_FRONT_DO_LEAVE_GAME);

    state.stage = OPENRAC_FRONT_STAGE_MENU;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_CREATE);
    session.drop();
    session.press(PRESS_BACK);
    CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_ONLINE).kind == OPENRAC_FRONT_DO_LEAVE_ONLINE);
}

// The first player opens their profile from the room's commands and takes one, or none.
void test_a_local_profile() {
    Session session;

    session.world.state.stage = OPENRAC_FRONT_STAGE_ROOM;
    make_local(session.world, 2);
    session.frame();
    session.press(PRESS_DOWN);
    session.press(PRESS_DOWN);
    session.press(PRESS_ACCEPT);
    session.frame();
    CHECK(session.front.popup_open());
    CHECK(session.canvas.shows("No profile"));
    session.drop();
    session.press(PRESS_DOWN);
    session.press(PRESS_ACCEPT);

    const openrac_front_command taken = session.find(OPENRAC_FRONT_DO_PROFILE);

    CHECK(taken.kind == OPENRAC_FRONT_DO_PROFILE);
    CHECK(taken.id == 0);
    CHECK(taken.value == 0);
}

// The console's language numbers go from 1, English, to this one, Italian.
constexpr int kLanguages = 5;

// Returns the lines of the last frame that leave the picture, and names them.
int lines_outside(const Session& session, int screen) {
    const float width = session.canvas.width();
    int outside = 0;

    for (const Recorder::Line& line : session.canvas.lines) {
        // What a clip cuts off is not on the picture.
        const float left = line.clip ? std::max(line.at.x, line.clip->x) : line.at.x;

        const float right = line.clip ? std::min(line.at.x + line.wide, line.clip->x + line.clip->w)
                                      : line.at.x + line.wide;

        if (left >= -1.0f && right <= width + 1.0f && line.at.y >= -1.0f
            && line.at.y <= kPictureHeight) {
            continue;
        }

        ++outside;
        std::fprintf(
            stderr,
            "  screen %d, %.0f wide: \"%s\" at %.0f, %.0f, %.0f wide\n",
            screen,
            width,
            line.text.c_str(),
            line.at.x,
            line.at.y,
            line.wide
        );
    }

    return outside;
}

// Checks that a solo host sees the translated start hint and START waits for a joining player.
void test_solo_start(float width) {
    // Use the same room in each language to check the whole line fits.
    for (int language = 1; language <= kLanguages; ++language) {
        openrac_say_in(language);
        Session session(width);
        openrac_front_state& state = session.world.state;

        state.stage = OPENRAC_FRONT_STAGE_ROOM;
        state.people_count = 1;
        state.match.players = 1;
        state.match.ready = 1;
        state.match.host = 1;
        state.match.can_start = 1;
        state.match.can_ready = 0;
        session.frame();
        session.frame();
        CHECK(session.canvas.shows(openrac_say("You may start alone")));
        CHECK(!session.canvas.shows(openrac_say("Waiting for players")));
        CHECK(lines_outside(session, OPENRAC_FRONT_STAGING) == 0);
        session.press(PRESS_START);
        CHECK(session.find(OPENRAC_FRONT_DO_START).kind == OPENRAC_FRONT_DO_START);

        // A guest whose slot has not arrived yet blocks a start too.
        state.match.can_start = 0;
        session.press(PRESS_START);
        CHECK(!session.canvas.shows(openrac_say("You may start alone")));
        CHECK(session.canvas.shows(openrac_say("Waiting for players")));
        CHECK(session.find(OPENRAC_FRONT_DO_START).kind == 0);

        // Once the guest has a row the host waits for READY.
        state.people_count++;
        state.match.players++;
        session.frame();
        CHECK(session.canvas.shows(openrac_say("Waiting for everyone to be ready")));
        state.match.ready++;
        session.frame();
        CHECK(session.canvas.shows(openrac_say("Waiting for players")));
        state.match.can_start = 1;
        session.frame();
        CHECK(session.canvas.shows(openrac_say("Everyone is ready")));
    }

    openrac_say_in(1);
}

// Draws `screen` until it stands still: `full` with every list filled, or with nothing in it.
void draw_screen(float width, int screen, bool full) {
    Session session(width);

    // Nothing has come from the server yet.
    if (!full) {
        session.world.state = {};
        session.world.state.stage = OPENRAC_FRONT_STAGE_MENU;
    }

    session.frame();
    session.open(screen, full);

    for (int n = 0; n < 40; ++n) {
        session.frame();
    }

    CHECK(session.front.screen() == screen);
    CHECK(!session.canvas.lines.empty());
    CHECK(lines_outside(session, screen) == 0);
}

// Every screen draws on both widths in each of the game's languages, with everything and with
// nothing to show, inside the picture.
void test_every_screen_draws() {
    for (int language = 1; language <= kLanguages; ++language) {
        openrac_say_in(language);

        for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
            for (int screen = OPENRAC_FRONT_ONLINE; screen < OPENRAC_FRONT_SCREENS; ++screen) {
                for (const bool full : {false, true}) {
                    if (!exists(screen)) {
                        continue;
                    }

                    draw_screen(width, screen, full);
                }
            }
        }
    }

    openrac_say_in(1);
}

// Local play's screens and popups stay inside the picture in every language too.
void test_every_local_screen_draws() {
    for (int language = 1; language <= kLanguages; ++language) {
        openrac_say_in(language);

        for (const float width : {kNarrowWidth, kWideWidth}) {
            for (const int stage :
                 {OPENRAC_FRONT_STAGE_MENU,
                  OPENRAC_FRONT_STAGE_ROOM,
                  OPENRAC_FRONT_STAGE_RESULTS}) {
                for (const Popup popup : {Popup::PICKER, Popup::PROFILE}) {
                    Session session(width);

                    session.world.state.stage = stage;
                    make_local(session.world, 1);
                    session.frame();
                    CHECK(lines_outside(session, session.front.screen()) == 0);

                    if (stage == OPENRAC_FRONT_STAGE_ROOM) {
                        session.front.show(popup);
                    }

                    for (int n = 0; n < 40; ++n) {
                        session.frame();
                    }

                    CHECK(session.canvas.broken == 0);
                    CHECK(lines_outside(session, session.front.screen()) == 0);
                }
            }
        }
    }

    openrac_say_in(1);
}

// ---- A server's rules ----

constexpr const char* kPrivacy = "The operator sees your IP address.";

// A list of `points` rules on one line, as a server sends them.
std::string long_rules(int points) {
    std::string out;

    for (int n = 1; n <= points; ++n) {
        out += (n > 1 ? " " : "") + std::to_string(n) + ". Rule number " + std::to_string(n)
               + " of 2. and more, which is long enough to need a second row on most pictures.";
    }

    return out;
}

// Shows rules `id` with `text`, as the game does while a player is on the way in.
void show_rules(openrac_front_state& state, std::uint32_t id, const char* text) {
    openrac_front_rules& rules = state.rules;

    rules = {};
    rules.id = id;
    rules.state = OPENRAC_FRONT_RULES_READY;
    rules.rules = text;
    rules.privacy = kPrivacy;
    put(rules.server, "Metropolis Nights");
    put(rules.address, "play.example.org:7770");
}

// Lets the box stand long enough for its buttons to answer.
void settle(Session& session) {
    Input idle;

    idle.seconds = 0.4f;

    for (int n = 0; n < 3; ++n) {
        session.frame(idle);
    }
}

// Up Your Arsenal keeps the same scores in view when a player switches from pad to touch.
// In Deadlocked's look all names of the results have the size of the longest, cup or not.
void test_results_have_one_size() {
    use_look(kDeadlocked);

    for (const int badges : {0, 1}) {
        Session session(512.0f);
        openrac_front_state& state = session.world.state;

        state.stage = OPENRAC_FRONT_STAGE_RESULTS;
        state.result_icons = badges;
        state.match.team_play = 0;
        put(session.world.results[0].person.name, "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWW");
        settle(session);
        std::set<std::pair<float, float>> sizes;
        std::size_t rows = 0;

        for (int n = 0; n < state.result_count; ++n) {
            for (const Recorder::Line& line : session.canvas.lines) {
                if (line.at.x < 200.0f && !line.text.empty()
                    && std::string(state.results[n].person.name)
                           .starts_with(line.text.substr(0, 5))) {
                    sizes.insert({line.style.size, line.style.across});
                    ++rows;
                }
            }
        }

        CHECK(rows > 2 && sizes.size() == 1);
    }

    use_look(kUpYourArsenal);
}

void test_results_keep_their_rows_on_touch() {
    Session session;

    session.frame();
    session.world.state.stage = OPENRAC_FRONT_STAGE_RESULTS;
    settle(session);

    // Every score in the fixture is 12.
    const auto scores = [&session] {
        std::vector<float> rows;

        for (const auto& line : session.canvas.lines) {
            if (line.text == "12") {
                rows.push_back(line.at.y);
            }
        }

        return rows;
    };
    const auto pad = scores();

    CHECK(!pad.empty());
    Input finger;

    finger.device = Device::TOUCH;
    session.frame(finger);
    CHECK(scores() == pad);
}

// Returns the answer given to the rules on show, -1 for none.
int rules_answer(Session& session, std::uint32_t id) {
    const openrac_front_command command = session.find(OPENRAC_FRONT_DO_ANSWER_RULES);

    return command.kind == OPENRAC_FRONT_DO_ANSWER_RULES && command.id == static_cast<int>(id)
               ? command.value
               : -1;
}

// Clicks on the text `label` of the last frame.
void click_on(Session& session, std::string_view label) {
    Input mouse;

    mouse.device = Device::KEYBOARD;
    mouse.has_pointer = true;

    for (const Recorder::Line& line : session.canvas.lines) {
        if (line.text == label) {
            mouse.pointer = {line.at.x + line.wide * 0.5f, line.at.y + 6.0f};
            // The hint at the bottom may have the same word.
            break;
        }
    }

    CHECK(mouse.pointer.x > 0.0f);
    session.frame(mouse);
    mouse.pointer_pressed = mouse.pointer_down = true;
    session.frame(mouse);
    mouse.pointer_pressed = mouse.pointer_down = false;
    mouse.pointer_released = true;
    session.frame(mouse);
}

// One press accepts, but not one made for the screen before; the answer is given once.
void test_rules_are_accepted_once() {
    Session session;

    session.frame();
    show_rules(session.world.state, 5, "Be kind.");
    session.drop();
    session.press(PRESS_ACCEPT);
    session.press(PRESS_ACCEPT);
    CHECK(rules_answer(session, 5) == -1);
    settle(session);
    CHECK(session.canvas.shows("Metropolis Nights") && session.canvas.shows("Be kind."));
    CHECK(session.canvas.shows(kPrivacy) && session.canvas.shows("play.example.org:7770"));
    CHECK(session.canvas.shows("OpenRAC does not run this server."));
    session.press(PRESS_ACCEPT);
    CHECK(rules_answer(session, 5) == 1);
    session.press(PRESS_ACCEPT);
    CHECK(rules_answer(session, 5) == -1 && !session.canvas.shows("Be kind."));

    // The next question is a new one. Back says no.
    show_rules(session.world.state, 6, "Be kind.");
    session.world.state.rules.changed = session.world.state.rules.official = 1;
    settle(session);
    CHECK(session.canvas.shows("The rules changed since you accepted them."));
    CHECK(!session.canvas.shows("OpenRAC does not run this server."));
    CHECK(!session.canvas.shows("play.example.org:7770"));
    session.press(PRESS_BACK);
    CHECK(rules_answer(session, 6) == 0);
    CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);

    // The pad goes to the other button, the mouse clicks either.
    show_rules(session.world.state, 7, "Be kind.");
    settle(session);
    session.press(PRESS_RIGHT);
    session.press(PRESS_ACCEPT);
    CHECK(rules_answer(session, 7) == 0);
    show_rules(session.world.state, 8, "Be kind.");
    settle(session);
    click_on(session, "ACCEPT");
    CHECK(rules_answer(session, 8) == 1);
    show_rules(session.world.state, 9, "Be kind.");
    settle(session);
    click_on(session, "CANCEL");
    CHECK(rules_answer(session, 9) == 0);
}

// Nothing can be accepted that is not there to read.
void test_rules_that_are_not_there() {
    Session session;

    session.frame();
    show_rules(session.world.state, 5, "");
    session.world.state.rules.state = OPENRAC_FRONT_RULES_LOADING;
    settle(session);
    CHECK(session.canvas.shows("Reading the server's rules..."));
    CHECK(!session.canvas.shows("ACCEPT"));
    session.world.state.rules.state = OPENRAC_FRONT_RULES_FAILED;
    settle(session);
    CHECK(!session.canvas.shows("ACCEPT") && session.canvas.shows("RETRY"));
    session.press(PRESS_ACCEPT);
    CHECK(rules_answer(session, 5) == 1);

    // The way out is open while they load.
    show_rules(session.world.state, 6, "");
    session.world.state.rules.state = OPENRAC_FRONT_RULES_LOADING;
    settle(session);
    session.press(PRESS_ACCEPT);
    CHECK(rules_answer(session, 6) == 0);

    // Rules read again have nothing to accept.
    show_rules(session.world.state, 7, "Be kind.");
    session.world.state.rules.review = 1;
    settle(session);
    CHECK(!session.canvas.shows("ACCEPT") && session.canvas.shows("CLOSE"));
    session.press(PRESS_BACK);
    CHECK(rules_answer(session, 7) == 0);
}

// Long rules are read to their end with the pad, the keyboard's keys, the wheel and a finger.
void test_long_rules_scroll() {
    const std::string text = long_rules(12);

    for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
        const auto open = [&](Session& session, std::uint32_t id) {
            show_rules(session.world.state, id, text.c_str());
            settle(session);
            CHECK(session.canvas.shows("1. Rule number 1 of 2. and more"));
            CHECK(!session.canvas.shows(kPrivacy) && session.canvas.shows("READ ON"));
        };
        const auto read_to_end = [&](Session& session, const Input& input, int most) {
            int tries = 0;

            for (; tries < most && !session.canvas.shows(kPrivacy); ++tries) {
                session.frame(input);
                session.frame();
            }

            CHECK(tries > 0 && tries < most);
        };

        Session session(width);

        session.frame();
        std::uint32_t id = 1;

        for (const std::uint32_t press : {PRESS_DOWN, PRESS_R1, PRESS_PAGE_DOWN, PRESS_END}) {
            Input input;

            input.presses = press;
            input.seconds = 0.4f;
            open(session, id);
            read_to_end(session, input, 60);
            // The buttons are there all the time.
            CHECK(session.canvas.shows("ACCEPT"));
            session.press(PRESS_ACCEPT);
            CHECK(rules_answer(session, id) == 1);
            ++id;
        }

        const Point middle{width * 0.5f, kPictureHeight * 0.5f};
        Input wheel;

        wheel.device = Device::KEYBOARD;
        wheel.has_pointer = true;
        wheel.pointer = middle;
        wheel.wheel = -1.0f;
        wheel.seconds = 0.4f;
        open(session, id);
        read_to_end(session, wheel, 60);
        ++id;

        open(session, id);
        Input finger;

        finger.device = Device::TOUCH;
        finger.has_pointer = finger.touch = finger.pointer_down = finger.pointer_pressed = true;
        finger.pointer = {middle.x, middle.y + 60.0f};
        finger.seconds = 0.4f;
        session.frame(finger);
        finger.pointer_pressed = false;
        finger.pointer_moved = true;

        for (int n = 0; n < 60 && !session.canvas.shows(kPrivacy); ++n) {
            finger.pointer.y -= 20.0f;
            session.frame(finger);
        }

        CHECK(session.canvas.shows(kPrivacy));
        CHECK(rules_answer(session, id) == -1);
    }
}

// Before the first login there are no menus: the rules stand alone, and nothing is left of them.
void test_rules_before_the_menus() {
    Session session;

    session.world.state = {};
    show_rules(session.world.state, 5, "Be kind.");
    settle(session);
    CHECK(session.canvas.shows("Be kind.") && session.canvas.shows("ONLINE PLAY"));
    CHECK(session.front.screen() == OPENRAC_FRONT_CLOSED);
    session.press(PRESS_ACCEPT);
    CHECK(rules_answer(session, 5) == 1);
    session.world.state.rules = {};
    session.frame();
    CHECK(session.canvas.lines.empty());
}

// Any text fits its box in every language and on both widths, whatever the server wrote.
void test_every_rules_box_draws() {
    const std::string list = long_rules(14);
    const std::string word(1000, 'W');
    const std::array<const char*, 5> texts{"x", list.c_str(), word.c_str(), "1. 2. 3.", "2. 1. "};

    for (int language = 1; language <= kLanguages; ++language) {
        openrac_say_in(language);

        for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
            for (const char* text : texts) {
                for (int look = 0; look < 16; ++look) {
                    Session session(width);

                    session.frame();
                    show_rules(session.world.state, 5, text);
                    openrac_front_rules& rules = session.world.state.rules;

                    rules.state = look % 4 == 3 ? OPENRAC_FRONT_RULES_READY : look % 4;
                    rules.changed = rules.locked = look / 4 % 2;
                    rules.review = look / 8;
                    put(rules.server, look % 2 == 0 ? "" : "A server with quite a long name, 32");
                    put(rules.address, std::string(253, 'a') + ":65535");
                    settle(session);
                    CHECK(lines_outside(session, -1) == 0);
                    CHECK(!session.canvas.clipped() && session.canvas.broken == 0);
                }
            }
        }
    }

    openrac_say_in(1);
}

// ---- The profile ----

// Opens a session on the way into online play, which asks for a profile.
void ask_for_profile(Session& session, int phase = OPENRAC_FRONT_ACCOUNT_EMPTY) {
    session.world.state = {};
    session.world.state.account.cover = session.world.state.account.ask = 1;
    session.world.state.account.phase = phase;
    settle(session);
}

// Types `text` into the field that has the caret.
void type(Session& session, const char* text) {
    Input input;

    input.device = Device::KEYBOARD;
    input.typed = text;
    session.frame(input);
    session.frame();
}

void click_on(Session& session, const char* label) {
    settle(session);

    for (const Recorder::Line& line : session.canvas.lines) {
        if (line.text == label) {
            session.click({line.at.x + line.wide * 0.5f, line.at.y});
            return;
        }
    }

    std::fprintf(stderr, "  no \"%s\" to click on\n", label);
    CHECK(false);
}

// The launcher ends the step under way.
void end_step(Session& session, const char* result) {
    ++session.world.state.account.step;
    put(session.world.state.account.result, result);
    settle(session);
}

// Returns the id of the profile's next command, -1 for none, and drops the others.
int profile_command(Session& session) {
    const openrac_front_command command = session.find(OPENRAC_FRONT_DO_ACCOUNT);

    return command.kind == 0 ? -1 : command.id;
}

// A new player types a name, sees the code and plays. Nothing else is asked.
void test_a_new_profile() {
    Session session;

    ask_for_profile(session);
    CHECK(session.canvas.shows("YOUR PROFILE") && session.front.screen() == OPENRAC_FRONT_CLOSED);
    session.press(PRESS_ACCEPT);
    settle(session);
    // With a pad or a finger the page is read before the on-screen keys come over it.
    CHECK(!session.front.editing());
    session.press(PRESS_ACCEPT);
    CHECK(session.front.ui().keys_out());

    Input input;

    input.typed = "Nova";
    session.frame(input);
    session.drop();
    input.typed.clear();
    input.edits = EDIT_ENTER;
    session.frame(input);

    const openrac_front_command command = session.find(OPENRAC_FRONT_DO_ACCOUNT);

    CHECK(command.kind == OPENRAC_FRONT_DO_ACCOUNT && command.id == OPENRAC_FRONT_PROFILE_CREATE);
    CHECK(command.name == std::string_view("Nova"));

    // Pressed again while the launcher works, nothing goes out twice and there is no way back.
    session.press(PRESS_ACCEPT);
    session.press(PRESS_BACK);
    CHECK(profile_command(session) == -1);

    session.world.state.account.phase = OPENRAC_FRONT_ACCOUNT_READY;
    session.world.state.account.coded = 1;
    put(session.world.state.account.code, "ABCD-EFGH-JKMN-PQRS");
    end_step(session, "ok");
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_SHOW_CODE);
    CHECK(session.canvas.shows("ABCD-EFGH-JKMN-PQRS"));
    session.press(PRESS_ACCEPT);
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_PLAY);

    // The way in is free: the box goes and leaves no trace.
    session.world.state.account.ask = 0;
    settle(session);
    CHECK(!session.canvas.shows("YOUR CODE") && session.canvas.shows("One moment..."));
}

// A name that is taken may be the player's own, from the website. The name need not be typed again.
void test_a_name_from_the_website() {
    Session session;

    ask_for_profile(session);
    session.press(PRESS_ACCEPT);
    type(session, "Nova");
    click_on(session, "CREATE");
    session.drop();
    end_step(session, "taken");
    CHECK(session.canvas.shows("IT IS MINE") && session.canvas.shows("OTHER NAME"));
    type(session, "secret");
    CHECK(!session.canvas.shows("secret"));
    click_on(session, "IT IS MINE");

    const openrac_front_command command = session.find(OPENRAC_FRONT_DO_ACCOUNT);

    CHECK(command.id == OPENRAC_FRONT_PROFILE_ADOPT);
    CHECK(command.name == std::string_view("Nova") && command.text == std::string_view("secret"));
    end_step(session, "password");
    CHECK(session.canvas.shows("IT IS MINE"));
    click_on(session, "OTHER NAME");
    settle(session);
    CHECK(session.canvas.shows("NEW PROFILE") && !session.canvas.shows("Nova"));
}

// A code brings a profile back. A wrong one says so, and keeps what was typed.
void test_a_profile_comes_back() {
    Session session;

    ask_for_profile(session);
    session.press(PRESS_DOWN);
    session.press(PRESS_ACCEPT);
    settle(session);
    type(session, "abcd efgh jkmn pqrs");
    click_on(session, "RESTORE");

    const openrac_front_command command = session.find(OPENRAC_FRONT_DO_ACCOUNT);

    CHECK(command.id == OPENRAC_FRONT_PROFILE_RESTORE);
    CHECK(command.text == std::string_view("abcd efgh jkmn pqrs"));
    end_step(session, "code");
    CHECK(session.canvas.shows("This code is not right. Check it."));
    CHECK(session.canvas.shows("abcd efgh jkmn pqrs"));
    click_on(session, "RESTORE");
    session.drop();
    session.world.state.account.phase = OPENRAC_FRONT_ACCOUNT_READY;
    end_step(session, "ok");
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_PLAY);
}

// A guest plays, and who turns back does not go online.
void test_the_ways_past_a_profile() {
    Session session;

    ask_for_profile(session);
    click_on(session, "PLAY AS A GUEST");
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_PLAY);
    session.press(PRESS_BACK);
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_CANCEL);

    // The next visit starts from the first step, though this one ended on another.
    click_on(session, "NEW PROFILE");
    settle(session);
    CHECK(session.canvas.shows("CREATE"));
    session.world.state.account.ask = 0;
    session.frame();
    session.world.state.account.ask = 1;
    settle(session);
    CHECK(session.canvas.shows("I HAVE A PROFILE"));

    // A profile that turns up by itself needs no answer.
    session.world.state.account.phase = OPENRAC_FRONT_ACCOUNT_READY;
    settle(session);
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_PLAY);
}

// Shows the settings of a profile that is there.
void open_settings(Session& session) {
    openrac_front_account& account = session.world.state.account;

    account.phase = OPENRAC_FRONT_ACCOUNT_READY;
    account.coded = 1;
    account.others = 2;
    put(account.name, "Nova");
    put(account.tag, "0421");
    put(account.site, "openrac.dev");
    put(account.code, "ABCD-EFGH-JKMN-PQRS");
    settle(session);
    click_on(session, "PROFILE");
    settle(session);
}

// A mouse resting over NEW PROFILE leaves the next choice to the pad.
void test_profile_pad_after_mouse() {
    Session session;

    ask_for_profile(session);

    Input input;

    for (const auto& line : session.canvas.lines) {
        if (line.text == "NEW PROFILE") {
            input.pointer = {line.at.x + line.wide * 0.5f, line.at.y};
            input.has_pointer = input.pointer_moved = true;
        }
    }

    CHECK(input.has_pointer);
    session.frame(input);
    input.presses = PRESS_DOWN;
    session.frame(input);
    input.presses = 0;
    input.pointer.x += 0.25f;
    session.frame(input);
    input.presses = PRESS_ACCEPT;
    session.frame(input);
    settle(session);
    CHECK(session.front.memory().account.step == AccountStep::RESTORE);
}

// The profile and its keys own the pad until the player returns to the online menu.
void test_profile_shortcuts() {
    Session session;

    open_settings(session);
    session.press(PRESS_SQUARE);
    session.press(PRESS_CIRCLE);
    CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
    CHECK(session.canvas.shows("DELETE PROFILE"));

    click_on(session, "CHANGE NAME");
    settle(session);
    session.press(PRESS_ACCEPT);
    CHECK(session.front.ui().keys_out());
    session.press(PRESS_ACCEPT);
    auto& name = session.front.memory().account.name;
    const auto typed = name;

    CHECK(!typed.empty());
    session.press(PRESS_CIRCLE);
    CHECK(name == typed + " ");
    session.press(PRESS_SQUARE);
    CHECK(name == typed);
    CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
    CHECK(session.front.ui().keys_out());

    // Close the keys, the name and the profile. Both online shortcuts work again.
    session.press(PRESS_BACK);
    session.press(PRESS_BACK);
    session.press(PRESS_BACK);
    settle(session);
    CHECK(!session.front.popup_open());
    session.press(PRESS_CIRCLE);
    CHECK(session.front.popup_open());
    session.press(PRESS_BACK);
    settle(session);
    session.press(PRESS_SQUARE);
    CHECK(session.front.screen() == OPENRAC_FRONT_SETTINGS);
}

// The online menu has the profile's settings, where there is one to keep.
void test_the_profiles_settings() {
    Session session;

    settle(session);
    CHECK(!session.canvas.shows("PROFILE"));
    open_settings(session);
    CHECK(session.canvas.shows("Nova #0421") && session.canvas.shows("DELETE PROFILE"));

    // What cannot be undone opens on CANCEL: a press too many deletes nothing.
    click_on(session, "DELETE PROFILE");
    settle(session);
    session.drop();
    session.press(PRESS_ACCEPT);
    CHECK(profile_command(session) == -1);
    settle(session);
    CHECK(session.canvas.shows("Nova #0421"));

    // The website's question opens on NO.
    click_on(session, "SIGN IN ON THE WEBSITE");
    settle(session);
    type(session, "k7rq-22xp");
    click_on(session, "NEXT");
    session.drop();
    end_step(session, "ok");
    CHECK(session.canvas.shows("YES"));
    session.press(PRESS_ACCEPT);
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_DECLINE);
    end_step(session, "ok");

    // Back closes the box, and then the menu is under the selection again.
    session.press(PRESS_BACK);
    settle(session);
    CHECK(!session.front.popup_open() && session.front.screen() == OPENRAC_FRONT_ONLINE);
}

// Checks that a late code cannot be skipped or lost through LOG OUT.
void test_wait_for_code() {
    Session session;

    ask_for_profile(session);
    click_on(session, "NEW PROFILE");
    type(session, "Nova");
    click_on(session, "CREATE");
    session.drop();
    session.world.state.account.phase = OPENRAC_FRONT_ACCOUNT_READY;
    session.world.state.account.coded = 1;
    end_step(session, "ok");
    session.drop();
    session.press(PRESS_ACCEPT);
    session.press(PRESS_BACK);
    CHECK(profile_command(session) == -1);
    put(session.world.state.account.code, "ABCD-EFGH-JKMN-PQRS");
    settle(session);
    CHECK(session.canvas.shows("ABCD-EFGH-JKMN-PQRS"));
    session.press(PRESS_ACCEPT);
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_PLAY);

    Session online;

    open_settings(online);
    online.world.state.account.code[0] = 0;
    click_on(online, "LOG OUT");
    online.drop();
    settle(online);
    Point logout{};

    // The title and first button have the same label.
    for (const Recorder::Line& line : online.canvas.lines) {
        // Only the lower label belongs to the button.
        if (line.text == "LOG OUT" && line.at.y > logout.y) {
            logout = {line.at.x + line.wide * 0.5f, line.at.y};
        }
    }

    CHECK(logout.y > 0);
    online.click(logout);
    CHECK(profile_command(online) == -1);
    put(online.world.state.account.code, "ABCD-EFGH-JKMN-PQRS");
    settle(online);
    online.click(logout);
    CHECK(profile_command(online) == OPENRAC_FRONT_PROFILE_LEAVE);
}

// Checks the website limit in bytes, including pasted multibyte letters.
void test_password_limit() {
    // The website accepts 72 UTF-8 bytes, including spaces.
    const std::string password = std::string(64, 'x') + "ą üabc";

    // A byte beyond the limit requires a visible error.
    for (const auto& input : {password, password + "!"}) {
        Session session;

        ask_for_profile(session);
        click_on(session, "NEW PROFILE");
        type(session, "Nova");
        click_on(session, "CREATE");
        session.drop();
        end_step(session, "taken");
        type(session, input.c_str());
        click_on(session, "IT IS MINE");
        const auto command = session.find(OPENRAC_FRONT_DO_ACCOUNT);

        // No truncated prefix may be sent.
        if (input == password) {
            CHECK(command.id == OPENRAC_FRONT_PROFILE_ADOPT && command.text == input);
        } else {
            settle(session);
            CHECK(!command.kind && session.canvas.shows("Password too long"));
        }
    }
}

// Checks a lost popup both before CREATE ends and while the code is on screen.
void test_code_survives_stage_change() {
    Session session;

    open_settings(session);
    session.world.state.stage = OPENRAC_FRONT_STAGE_NONE;
    session.frame();
    session.world.state.stage = OPENRAC_FRONT_STAGE_MENU;
    session.world.state.account.coded = OPENRAC_FRONT_CODE_UNSEEN;
    end_step(session, "ok");
    settle(session);
    CHECK(session.canvas.shows("YOUR CODE"));
    session.front.reset();
    settle(session);
    CHECK(session.canvas.shows("YOUR CODE"));
    session.drop();
    session.press(PRESS_ACCEPT);
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_PLAY);
}

// Checks guest play during a slow open and Back on the next visit.
void test_opening_timeout() {
    Session session;

    ask_for_profile(session, OPENRAC_FRONT_ACCOUNT_OPENING);
    CHECK(!session.canvas.shows("NEW PROFILE") && !session.canvas.shows("I HAVE A PROFILE"));
    click_on(session, "PLAY AS A GUEST");
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_PLAY);
    session.press(PRESS_BACK);
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_CANCEL);
}

// Checks a pasted code and device changes while the player edits it.
void test_profile_devices() {
    Session session;

    ask_for_profile(session);
    click_on(session, "I HAVE A PROFILE");
    settle(session);
    session.press(PRESS_ACCEPT);
    CHECK(session.front.ui().keys_out());
    Input input;

    input.device = Device::KEYBOARD;
    input.typed = "abcd efgh jkmn pqrs\r\n";
    session.frame(input);
    CHECK(!session.front.ui().keys_out());
    input.typed.clear();
    input.device = Device::TOUCH;
    session.frame(input);
    CHECK(session.front.ui().keys_out());
    input.device = Device::KEYBOARD;
    input.edits = EDIT_ENTER;
    session.frame(input);
    const auto command = session.find(OPENRAC_FRONT_DO_ACCOUNT);

    CHECK(command.id == OPENRAC_FRONT_PROFILE_RESTORE);
    CHECK(command.text == std::string_view("abcd efgh jkmn pqrs"));
}

// Checks entry using only the mouse, which shares the keyboard's prompt device.
void test_profile_mouse() {
    Session session;

    ask_for_profile(session);
    click_on(session, "NEW PROFILE");
    settle(session);
    Point field{};

    // The field starts below its 17-unit label.
    for (const Recorder::Line& line : session.canvas.lines) {
        // Aim a little below the centre of the label.
        if (line.text == "NAME") {
            field = {line.at.x + line.wide * 0.5f, line.at.y + 21.0f};
        }
    }

    CHECK(field.y > 0);
    session.click(field, Device::KEYBOARD);
    Input mouse;

    mouse.device = Device::KEYBOARD;
    mouse.has_pointer = true;
    session.frame(mouse);
    CHECK(session.front.ui().keys_out());

    // A failed check should not try to click keys that never opened.
    if (session.front.ui().keys_out()) {
        click_on(session, "a");
        click_on(session, "b");
        click_on(session, "c");
        click_on(session, "Done");
        settle(session);
        const auto command = session.find(OPENRAC_FRONT_DO_ACCOUNT);

        CHECK(command.id == OPENRAC_FRONT_PROFILE_CREATE);
        CHECK(command.name == std::string_view("abc"));
    }
}

// Checks that Enter advances to the password and sends only after the second field.
void test_website_keyboard() {
    Session session;

    ask_for_profile(session);
    click_on(session, "I HAVE A PROFILE");
    click_on(session, "NO CODE");
    settle(session);
    Input input;

    input.device = Device::KEYBOARD;
    input.typed = "Nova";
    input.edits = EDIT_ENTER;
    session.frame(input);
    CHECK(profile_command(session) == -1);
    input.typed = "two words ü";
    session.frame(input);
    const auto command = session.find(OPENRAC_FRONT_DO_ACCOUNT);

    CHECK(command.id == OPENRAC_FRONT_PROFILE_ADOPT);
    CHECK(command.name == std::string_view("Nova"));
    CHECK(command.text == std::string_view("two words ü"));
}

// Checks the warning for another network and a refusal with Back.
void test_website_back() {
    Session session;

    open_settings(session);
    click_on(session, "SIGN IN ON THE WEBSITE");
    type(session, "ABCD2345");
    click_on(session, "NEXT");
    session.drop();
    session.world.state.account.network = 2;
    end_step(session, "ok");
    CHECK(session.canvas.shows("another network"));
    session.press(PRESS_BACK);
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_DECLINE);
}

// Checks that a forgotten passphrase never becomes a website password.
void test_locked_profile() {
    Session session;

    ask_for_profile(session);
    session.world.state.account.phase = OPENRAC_FRONT_ACCOUNT_LOCKED;
    settle(session);
    type(session, "old passphrase");
    click_on(session, "OPEN");
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_UNLOCK);
    end_step(session, "password");
    CHECK(session.canvas.shows("passphrase is not right"));
    click_on(session, "I FORGOT IT");
    click_on(session, "NO CODE");
    CHECK(session.front.memory().account.password.empty());
    session.press(PRESS_BACK);
    settle(session);
    CHECK(session.canvas.shows("RESTORE"));
    session.press(PRESS_BACK);
    settle(session);
    CHECK(session.canvas.shows("I FORGOT IT"));
    click_on(session, "GUEST");
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_PLAY);
}

// Checks that a used or expired browser code can be replaced without another approval.
void test_website_expiry() {
    Session session;

    open_settings(session);
    click_on(session, "SIGN IN ON THE WEBSITE");
    click_on(session, "NEXT");
    CHECK(profile_command(session) == -1);
    settle(session);
    CHECK(session.canvas.shows("This code is not right"));
    type(session, "ABCD2345");
    click_on(session, "NEXT");
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_WEBSITE);
    end_step(session, "invalid");
    CHECK(session.canvas.shows("This code is not right"));
    click_on(session, "NEXT");
    session.drop();
    end_step(session, "ok");
    click_on(session, "YES");
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_APPROVE);
    session.world.state.account.site[0] = 0;
    end_step(session, "expired");
    CHECK(session.canvas.shows("too old") && session.canvas.shows("NEXT"));
    CHECK(!session.canvas.shows("YES"));
}

// Run the game's scripted walk with the real pages and a launcher that answers here.
void test_profile_walk() {
    constexpr auto kName = "Q83490251";
    constexpr auto kCode = "9AZQ-JKMN-P3YR-VX72";
    Session session;
    ProfileWalk walk(kName);
    auto& state = session.world.state;
    auto& account = state.account;
    int plays = 0;

    ask_for_profile(session);

    for (int n = 0; n < 2000 && walk.page() != "restored"; ++n) {
        const auto input = walk.frame(session.front, state);
        if (walk.page() == "code" && input.presses == PRESS_ACCEPT) {
            CHECK(walk.view(session.front, state) == "your code");
        }
        session.frame(input);
        const auto command = session.find(OPENRAC_FRONT_DO_ACCOUNT);

        if (!command.kind) {
            continue;
        }

        switch (command.id) {
            case OPENRAC_FRONT_PROFILE_CREATE:
                CHECK(command.name == std::string_view(kName));
                account.coded = OPENRAC_FRONT_CODE_UNSEEN;
                break;
            case OPENRAC_FRONT_PROFILE_SHOW_CODE:
                put(account.code, kCode);
                continue;
            case OPENRAC_FRONT_PROFILE_PLAY:
                ++plays;
                put(state.me.name, kName);
                account.ask = account.cover = 0;
                account.coded = 1;
                // Simulate the disc waiting inside PROFILES after DONE.
                for (int frame = 0; frame < 20; ++frame) {
                    CHECK(walk.view(session.front, state) == "login");
                    const auto wait = walk.frame(session.front, state);
                    CHECK(!wait.presses);
                    session.frame(wait);
                }
                state.stage = OPENRAC_FRONT_STAGE_MENU;
                continue;
            case OPENRAC_FRONT_PROFILE_LEAVE:
                CHECK(plays == 1);
                state.stage = OPENRAC_FRONT_STAGE_NONE;
                account = {};
                ask_for_profile(session);
                continue;
            case OPENRAC_FRONT_PROFILE_RESTORE:
                CHECK(command.text == std::string_view("9AZQJKMNP3YRVX72"));
                break;
            default:
                CHECK(false);
                return;
        }

        account.phase = OPENRAC_FRONT_ACCOUNT_READY;
        put(account.name, kName);
        put(account.tag, "0421");
        put(account.result, "ok");
        ++account.step;
    }

    CHECK(walk.page() == "restored" && plays == 2);
}

// The player can back out of a long registration, and sees a rate limit in plain words.
void test_slow_profile() {
    Session session;

    ask_for_profile(session);
    click_on(session, "NEW PROFILE");
    type(session, "Nova");
    click_on(session, "CREATE");
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_CREATE);
    end_step(session, "quota");
    CHECK(session.canvas.shows("Too many requests"));
    click_on(session, "CREATE");
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_CREATE);
    session.world.state.account.busy = 1;
    put(session.world.state.account.result, "slow");
    settle(session);
    CHECK(session.canvas.shows("Still working"));
    session.press(PRESS_BACK);
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_CANCEL);
    click_on(session, "BACK");
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_CANCEL);
}

// Checks the name limit and the two distinct name refusals.
void test_profile_names() {
    // Try both ends of the range and one letter past each.
    for (const auto* name : {"ab", "abc", "abcdefghijklmnop", "abcdefghijklmnopq"}) {
        Session session;

        ask_for_profile(session);
        click_on(session, "NEW PROFILE");
        type(session, name);
        click_on(session, "CREATE");
        const auto command = session.find(OPENRAC_FRONT_DO_ACCOUNT);

        // The seventeenth character cannot be typed.
        CHECK(command.id == OPENRAC_FRONT_PROFILE_CREATE);
        CHECK(command.name == std::string_view(name).substr(0, 16));
        end_step(session, "name");
        CHECK(session.canvas.shows("3 to 16"));
        click_on(session, "CREATE");
        end_step(session, "close");
        CHECK(session.canvas.shows("too much like"));
    }
}

// Checks that a refused restore keeps the typed code and shows the reason.
void test_restore_errors() {
    // Try an empty code, both wrong lengths and the excluded signs.
    for (const auto* text : {"", "ABCD-EFGH-JKLM-NPQ", "ABCD-EFGH-JKLM-NPQRS", "0O1I"}) {
        Session session;

        ask_for_profile(session);
        click_on(session, "I HAVE A PROFILE");
        type(session, text);
        click_on(session, "RESTORE");

        // The launcher rejects malformed codes without consulting the hub.
        if (*text) {
            CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_RESTORE);
            end_step(session, "code");
        }

        CHECK(session.canvas.shows("This code is not right"));
        CHECK(session.front.memory().account.code == text);
    }
}

// Checks the messages the hub can give after a restore.
void test_restore_refusals() {
    const std::pair<const char*, const char*> reasons[] =
        {{"deleted", "was deleted"}, {"full", "Too many devices"}, {"offline", "does not answer"}};

    // Each refusal leaves the same code available for correction.
    for (const auto& [word, message] : reasons) {
        Session session;

        ask_for_profile(session);
        click_on(session, "I HAVE A PROFILE");
        type(session, "ABCD-EFGH-JKMN-PQRS");
        click_on(session, "RESTORE");
        end_step(session, word);
        CHECK(session.canvas.shows(message));
        CHECK(session.front.memory().account.code == "ABCD-EFGH-JKMN-PQRS");
    }
}

// Checks that rejected website passwords and a temporary limit leave the box usable.
void test_website_refusals() {
    Session session;

    ask_for_profile(session);
    click_on(session, "NEW PROFILE");
    type(session, "Nova");
    click_on(session, "CREATE");
    end_step(session, "taken");
    type(session, "wrong");

    // The hub can throttle repeated wrong passwords.
    for (const auto* word : {"password", "password", "busy"}) {
        click_on(session, "IT IS MINE");
        end_step(session, word);

        // A throttle needs a different explanation from a wrong password.
        if (std::string_view(word) == "busy") {
            CHECK(session.canvas.shows("Wait"));
        } else {
            CHECK(session.canvas.shows("Wrong name or password") && session.canvas.shows("code"));
        }
    }

    click_on(session, "OTHER NAME");
    CHECK(session.front.memory().account.password.empty());
    CHECK(session.front.memory().account.name.empty());
}

// Presses Accept without moving the selection. A complete code enables both logout choices.
void check_confirmation(AccountStep step, int expected) {
    Session session;
    auto& account = session.world.state.account;

    account.phase = OPENRAC_FRONT_ACCOUNT_READY;
    account.coded = 1;
    account.others = 1;
    put(account.name, "Nova");
    put(account.code, "ABCD-EFGH-JKMN-PQRS");
    put(account.site, "openrac.dev");
    settle(session);
    show_account(session.front);
    session.front.memory().account.step = step;
    settle(session);
    session.drop();
    session.press(PRESS_ACCEPT);
    CHECK(profile_command(session) == expected);

    // Only the website needs to wait for a reply to the refusal.
    if (step != AccountStep::APPROVE) {
        CHECK(session.front.memory().account.step == AccountStep::HOME);
    }
}

// Checks that the initial selection never authorizes a change in any disc language.
void test_confirmation_focus() {
    // A dismissal sends no command unless there is a code or website prompt to close.
    for (int language = 1; language <= kLanguages; ++language) {
        openrac_say_in(language);
        check_confirmation(AccountStep::DELETE, -1);
        check_confirmation(AccountStep::LEAVE, OPENRAC_FRONT_PROFILE_HIDE_CODE);
        check_confirmation(AccountStep::OTHERS, -1);
        check_confirmation(AccountStep::APPROVE, OPENRAC_FRONT_PROFILE_DECLINE);
    }

    openrac_say_in(1);
}

// Checks both directions of Tab from a field that has the caret.
void test_profile_tab() {
    Session session;
    Input key;

    ask_for_profile(session);
    click_on(session, "I HAVE A PROFILE");
    click_on(session, "NO CODE");
    key.device = Device::KEYBOARD;
    type(session, "Nova");
    CHECK(session.front.editing());
    key.presses = PRESS_NEXT;
    session.frame(key);
    CHECK(!session.front.editing());
    type(session, "secret");
    CHECK(session.front.memory().account.password == "secret");
    key.presses = PRESS_PREVIOUS;
    session.frame(key);
    CHECK(!session.front.editing());
    type(session, "2");
    CHECK(session.front.memory().account.name == "Nova2");
    CHECK(profile_command(session) == -1);
}

// Checks that leaving recovery removes the words even when another page reuses that field.
void test_forget_recovery() {
    Session session;

    ask_for_profile(session);
    click_on(session, "I HAVE A PROFILE");
    type(session, "visible words");
    CHECK(session.canvas.shows("visible words"));
    session.press(PRESS_BACK);
    CHECK(session.front.memory().account.code.empty());
    click_on(session, "I HAVE A PROFILE");
    CHECK(!session.canvas.shows("visible words"));
    type(session, "another phrase");
    click_on(session, "NO CODE");
    CHECK(session.front.memory().account.code.empty());
}

// Checks that the restore page explains where the optional passphrase goes in each language.
void test_recovery_help() {
    // The disc orders Spanish before German.
    constexpr std::array<const char*, kLanguages> kPhrase{
        "passphrase", "phrase secrète", "frase de contraseña", "Passphrase", "frase segreta"
    };

    // Join the lines so a word wrap cannot change the check.
    for (int language = 1; language <= kLanguages; ++language) {
        Session session;
        std::string message;

        openrac_say_in(language);
        ask_for_profile(session);
        click_on(session, openrac_say("I HAVE A PROFILE"));
        settle(session);

        // The instruction can span several lines in the narrow box.
        for (const auto& line : session.canvas.lines) {
            message += line.text + " ";
        }

        const auto phrase = message.find(kPhrase[language - 1]);

        CHECK(phrase != std::string::npos && message.find("24") < phrase);
    }

    openrac_say_in(1);
}

// Submits a recovery phrase or passphrase and checks that it is sent whole or refused.
void check_recovery_input(bool locked, const std::string& input) {
    Session session;

    // Locked profiles open directly on the passphrase field.
    if (locked) {
        ask_for_profile(session, OPENRAC_FRONT_ACCOUNT_LOCKED);
    } else {
        ask_for_profile(session);
        click_on(session, "I HAVE A PROFILE");
    }

    type(session, input.c_str());
    click_on(session, locked ? "OPEN" : "RESTORE");
    const auto command = session.find(OPENRAC_FRONT_DO_ACCOUNT);

    // An oversized value stays in the editor for correction.
    if (input.size() < sizeof command.text) {
        CHECK(command.kind == OPENRAC_FRONT_DO_ACCOUNT && command.text == input);
    } else {
        settle(session);
        CHECK(!command.kind && session.canvas.shows("255 UTF-8"));
    }
}

// Checks both fields against the command's byte limit, including a paste past the editor limit.
void test_recovery_length() {
    // Leave room for the terminator and a two-byte final character.
    constexpr std::size_t kLimit = sizeof(openrac_front_command::text) - 1;
    const std::string exact = std::string(kLimit - 2, 'a') + "ü";

    // A multibyte value can exceed the limit even when the editor accepts every character.
    for (const auto& input : {exact, exact + "ü", std::string(kLimit + 1, 'x')}) {
        check_recovery_input(false, input);
        check_recovery_input(true, input);
    }
}

// Checks the documented server page action against the parser and the online menu.
void test_server_profile_action() {
    Session session;

    session.world.state.account.phase = OPENRAC_FRONT_ACCOUNT_EMPTY;
    settle(session);
    session.front.describe(described(R"({"schema":3,"revision":1,"show":"event","screens":[
        {"id":"event","title":"Event","on":["online"],"items":[
        {"kind":"button","label":"MY PROFILE","action":"game:profile"}]}]})"));
    click_on(session, "MY PROFILE");
    settle(session);
    CHECK(session.front.popup_open() && session.canvas.shows("NEW PROFILE"));
}

// The code on show from the settings does not send the player online again.
void test_a_code_to_look_at() {
    Session session;

    open_settings(session);
    click_on(session, "SHOW MY CODE");
    settle(session);
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_SHOW_CODE);
    CHECK(session.canvas.shows("ABCD-EFGH-JKMN-PQRS"));
    session.press(PRESS_ACCEPT);
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_HIDE_CODE);

    // A stage change can also close the code without a button press.
    click_on(session, "SHOW MY CODE");
    session.drop();
    session.world.state.stage = OPENRAC_FRONT_STAGE_NONE;
    session.frame();
    CHECK(profile_command(session) == OPENRAC_FRONT_PROFILE_HIDE_CODE);
}

// A finger gets the same on-screen keys as a pad, a keyboard none.
void test_who_needs_on_screen_keys() {
    for (const Device device :
         {Device::PLAYSTATION, Device::XBOX, Device::TOUCH, Device::KEYBOARD}) {
        Session session;
        Input input;

        ask_for_profile(session);
        input.device = device;
        input.presses = input.held = PRESS_ACCEPT;
        session.frame(input);
        input.presses = input.held = 0;
        session.frame(input);
        session.frame(input);
        input.presses = input.held = PRESS_ACCEPT;
        session.frame(input);
        CHECK(session.front.editing());
        CHECK(session.front.ui().keys_out() == (device != Device::KEYBOARD));
    }
}

// Every step fits its box in every language and width, with the longest name and every trouble.
void test_every_profile_box_draws() {
    constexpr std::array<const char*, 21> kResults{"slow",     "timeout", "same",    "length",
                                                   "ok",       "taken",   "close",   "name",
                                                   "password", "code",    "offline", "busy",
                                                   "quota",    "deleted", "wait",    "removed",
                                                   "cooldown", "full",    "expired", "invalid",
                                                   "failed"};

    for (int language = 1; language <= kLanguages; ++language) {
        openrac_say_in(language);

        for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
            for (int step = 0; step <= static_cast<int>(AccountStep::DELETE); ++step) {
                for (std::size_t n = 0; n < kResults.size(); ++n) {
                    Session session(width);
                    openrac_front_account& account = session.world.state.account;

                    account.phase = n % 2 == 0 && step == 0 ? OPENRAC_FRONT_ACCOUNT_EMPTY
                                                            : OPENRAC_FRONT_ACCOUNT_READY;
                    account.coded = n % 3 != 0;
                    account.others = 4;
                    account.network = static_cast<int>(n % 3);
                    put(account.name, "WWWWWWWWWWWWWWWW");
                    put(account.tag, "9999");
                    put(account.site, std::string(63, 'w'));
                    put(account.code, "WWWW-WWWW-WWWW-WWWW");
                    settle(session);
                    show_account(session.front);
                    session.frame();
                    session.front.memory().account.step = static_cast<AccountStep>(step);
                    session.front.memory().account.name = "WWWWWWWWWWWWWWWW";
                    session.front.memory().account.doing = OPENRAC_FRONT_PROFILE_RENAME + 1;
                    account.busy = std::string_view(kResults[n]) == "slow";
                    end_step(session, kResults[n]);
                    CHECK(session.front.popup_open());
                    CHECK(lines_outside(session, -1) == 0);
                    CHECK(!session.canvas.clipped() && session.canvas.broken == 0);
                }
            }
        }
    }

    openrac_say_in(1);
}

// The list of servers ends with the row that adds one, and only a server of the player's goes.
void test_a_players_own_servers() {
    Session session;

    session.world.state.server_count = 2;
    session.world.servers[0].flags = OPENRAC_FRONT_SERVER_OFFICIAL;
    session.world.servers[1].flags = OPENRAC_FRONT_SERVER_OWN;
    session.frame();
    session.open(OPENRAC_FRONT_SERVERS);
    settle(session);
    CHECK(session.canvas.shows("RULES") && session.canvas.shows("Add a server..."));
    // The hub's servers and the player's own each stand under their heading, which takes no
    // selection.
    CHECK(session.canvas.shows("OFFICIAL") && session.canvas.shows("YOUR SERVERS"));
    session.press(PRESS_START);
    CHECK(session.find(OPENRAC_FRONT_DO_SHOW_RULES).key == session.world.servers[0].key);
    session.press(PRESS_DOWN);
    session.press(PRESS_START);
    session.frame();
    CHECK(session.find(OPENRAC_FRONT_DO_REMOVE_SERVER).kind == 0);
    CHECK(session.canvas.shows("your list?"));
    session.press(PRESS_LEFT);
    session.press(PRESS_ACCEPT);
    CHECK(session.find(OPENRAC_FRONT_DO_REMOVE_SERVER).key == session.world.servers[1].key);
    session.frame();
    session.press(PRESS_DOWN);
    session.press(PRESS_ACCEPT);
    session.frame();
    Input typed;

    typed.typed = "play.example.org";
    typed.has_keyboard = true;
    session.frame(typed);
    typed.typed.clear();
    typed.edits = EDIT_ENTER;
    session.frame(typed);
    const openrac_front_command add = session.find(OPENRAC_FRONT_DO_ADD_SERVER);

    CHECK(add.kind == OPENRAC_FRONT_DO_ADD_SERVER);
    CHECK(std::string_view(add.text) == "play.example.org");

    // With no server at all the row is still there.
    session.world.state.server_count = 0;
    session.frame();
    session.press(PRESS_ACCEPT);
    session.frame();
    CHECK(session.canvas.shows("ADD A SERVER"));
}

// Fills every text of `world` a player or a server chooses to its last byte.
void lengthen(World& world) {
    const auto fill = []<std::size_t N>(char (&field)[N]) {
        put(field, std::string(N - 1, 'W'));
    };
    const auto person = [&fill](openrac_front_person& each) {
        fill(each.name);
        fill(each.tag);
        fill(each.clan);
        fill(each.where);
        fill(each.skin_name);
        each.ping = 999;
    };
    std::ranges::for_each(world.friends, person);
    std::ranges::for_each(world.people, person);
    person(world.state.me);

    for (openrac_front_server& server : world.servers) {
        fill(server.name);
        fill(server.region);
        fill(server.offers);
        fill(server.about);
        server.players = server.capacity = 99999;
    }

    for (openrac_front_game& game : world.games) {
        fill(game.name);
        fill(game.host);
        fill(game.map_name);
        fill(game.mode_name);
        fill(game.rules);
        fill(game.reason);
    }

    for (openrac_front_room& room : world.rooms) {
        fill(room.name);
        room.players = 99999;
    }

    for (openrac_front_option& option : world.options) {
        fill(option.label);
        fill(option.value);
        fill(option.help);
    }

    for (openrac_front_fact& fact : world.facts) {
        fill(fact.label);
        fill(fact.value);
    }

    for (openrac_front_result& result : world.results) {
        person(result.person);
    }

    for (openrac_front_coop_game& game : world.campaigns) {
        fill(game.host);
        fill(game.planet.name);
        fill(game.mission);
        fill(game.reason);
        game.ping = 999;
    }

    for (openrac_front_save& save : world.saves) {
        fill(save.planet.name);
        fill(save.bolts);
        fill(save.saved);
    }

    for (openrac_front_mission& mission : world.missions) {
        fill(mission.name);
    }

    for (openrac_front_option& option : world.campaign_options) {
        fill(option.label);
        fill(option.value);
        fill(option.help);
    }

    openrac_front_state& state = world.state;

    fill(state.coop.planet.name);
    fill(state.coop.difficulty_about);
    fill(state.coop.access);
    std::ranges::fill(state.coop.difficulties, "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW");
    fill(state.clan_name);
    fill(state.clan_tag);
    fill(state.voice_trouble);
    fill(state.match.name);
    fill(state.match.map_name);
    fill(state.match.mode_name);
    fill(state.match.rules);
    fill(state.match.host_name);

    state.match.teams = OPENRAC_FRONT_TEAMS;

    for (auto& name : state.match.team_names) {
        fill(name);
    }
}

// Returns whether two texts of the last frame print over each other, or one leaves the picture.
bool collides(const Recorder& canvas) {
    std::vector<Area> texts;

    // Every text follows its own shadow.
    for (std::size_t n = 1; n < canvas.lines.size(); n += 2) {
        const Recorder::Line& line = canvas.lines[n];
        Area box{line.at.x, line.at.y, line.wide, 10.0f};

        if (line.clip) {
            box = intersect(box, *line.clip);
        }

        if (box.w > 0.0f && box.h > 0.0f) {
            texts.push_back(box);
        }
    }

    for (std::size_t n = 0; n < texts.size(); ++n) {
        if (texts[n].x < 0.0f || texts[n].right() > canvas.width()) {
            return true;
        }

        for (std::size_t m = n + 1; m < texts.size(); ++m) {
            const Area both = intersect(texts[n], texts[m]);

            if (both.w > 1.0f && both.h > 1.0f) {
                return true;
            }
        }
    }

    return false;
}

// Whether what the selected row holds stands clear of the light corners of Deadlocked's selection,
// which reach this far into it. Of a popup, only the texts from its `title` on count: the page
// behind it is still drawn.
bool clear_of_the_marks(const Recorder& canvas, std::string_view title = {}) {
    constexpr float kCorner = 7.7f;
    const Area& box = canvas.marked;

    // A small one has no corners.
    if (&look() != &kDeadlocked || box.w < 28.0f || box.h < 12.0f) {
        return true;
    }

    const float left = box.x + kCorner;
    const float right = box.right() - kCorner;

    const auto stands = [&](float x, float past, float middle) {
        const bool in_row =
            middle > box.y && middle < box.bottom() && past > box.x && x < box.right();
        return !in_row || (x >= left && past <= right);
    };

    // Every text follows its own shadow.
    bool counts = title.empty();

    for (std::size_t n = 1; n < canvas.lines.size(); n += 2) {
        const Recorder::Line& line = canvas.lines[n];

        counts = counts || line.text == title;

        if (counts && !stands(line.at.x, line.at.x + line.wide, line.at.y + 6.0f)) {
            return false;
        }
    }

    return !title.empty() || std::ranges::all_of(canvas.icons, [&](const Area& icon) {
        return icon.w > 20.0f || stands(icon.x, icon.right(), icon.middle_y());
    });
}

// The selection's corners cover no letter and no icon, on every page and every tab of it.
void test_the_selection_covers_nothing() {
    for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
        for (int screen = OPENRAC_FRONT_ONLINE; screen < OPENRAC_FRONT_SCREENS; ++screen) {
            if (screen == OPENRAC_FRONT_PAGE || !exists(screen)) {
                continue;
            }

            Session session(width);

            session.world.state.stage =
                screen == OPENRAC_FRONT_STAGING   ? OPENRAC_FRONT_STAGE_ROOM
                : screen == OPENRAC_FRONT_LOADING ? OPENRAC_FRONT_STAGE_LOADING
                : screen == OPENRAC_FRONT_RESULTS ? OPENRAC_FRONT_STAGE_RESULTS
                                                  : OPENRAC_FRONT_STAGE_MENU;
            session.frame();

            if (session.world.state.stage == OPENRAC_FRONT_STAGE_MENU) {
                session.open(screen);
            }

            for (const std::uint32_t press :
                 {0u,
                  PRESS_DOWN | 0u,
                  PRESS_DOWN | 0u,
                  PRESS_R1 | 0u,
                  PRESS_DOWN | 0u,
                  PRESS_R1 | 0u,
                  PRESS_RIGHT | 0u}) {
                session.press(press);
                settle(session);

                // In staging R1 opens Quick Chat above the room's names and icons.
                const bool quick = session.front.popup_open() && session.canvas.shows("QUICK CHAT");
                const auto title = quick ? "QUICK CHAT" : "";
                if (!clear_of_the_marks(session.canvas, title)) {
                    std::printf(
                        "the selection covers something: screen %d, width %.0f\n", screen, width
                    );
                }

                CHECK(clear_of_the_marks(session.canvas, title));
            }
        }
    }
}

// Nor in the popups with rows: a player's card, and the filters of FIND GAME.
void test_the_selection_covers_nothing_in_popups() {
    struct Way {
        int screen;
        std::uint32_t press;
        const char* title;
    };

    for (const Way way :
         {Way{OPENRAC_FRONT_FRIENDS, PRESS_ACCEPT, "PLAYER DETAILS"},
          Way{OPENRAC_FRONT_FIND, PRESS_SQUARE, "FILTERS"}}) {
        for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
            Session session(width);

            session.frame();
            session.open(way.screen);
            settle(session);
            session.press(way.press);
            settle(session);
            CHECK(session.front.popup_open() && session.canvas.shows(way.title));

            for (int n = 0; n < 12; ++n) {
                CHECK(clear_of_the_marks(session.canvas, way.title));
                session.press(PRESS_DOWN);
                settle(session);
            }
        }
    }
}

// A record is only read: no row of it is marked.
void test_a_record_has_no_selection() {
    if (&look() != &kDeadlocked) {
        return;
    }

    Session session;

    session.frame();
    session.open(OPENRAC_FRONT_STATS);
    settle(session);
    CHECK(session.canvas.focus.w == 0.0f);
}

// A ranked name of 15 letters keeps a gap to the clan beside it, and a member's place reads as a
// friend's does.
void test_columns_keep_a_gap() {
    for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
        Session session(width);
        std::array<openrac_front_rank, 1> ranks{};

        put(ranks[0].name, "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWW");
        put(ranks[0].clan, "QFRCQ");
        put(ranks[0].record, "9999 - 9999");
        put(ranks[0].score, "99999");
        ranks[0].place = 31;
        session.world.state.ranks = ranks.data();
        session.world.state.rank_count = 1;
        put(session.world.friends[0].where, "Catacrom Graveyard, Conquest");
        session.world.state.clan = session.world.friends.data();
        session.frame();
        session.front.memory().stat_tab = 3;
        session.open(OPENRAC_FRONT_STATS);
        settle(session);
        const Recorder::Line* name = nullptr;
        const Recorder::Line* clan = nullptr;

        for (const Recorder::Line& line : session.canvas.lines) {
            name = line.text.starts_with("WWWWW") ? &line : name;
            clan = line.text == "QFRCQ" ? &line : clan;
        }

        CHECK(name != nullptr);
        CHECK(clan == nullptr || name == nullptr || name->at.x + name->wide + 6.0f <= clan->at.x);
    }
}

// A game's name ends before the number of its players, however long it is.
void test_a_game_keeps_its_name_clear() {
    for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
        Session session(width);

        put(session.world.games[0].name, "Tower free for all nights");
        session.world.games[0].players = 23;
        session.world.games[0].most = 24;
        session.frame();
        session.open(OPENRAC_FRONT_FIND);
        settle(session);
        const Recorder::Line* name = nullptr;
        const Recorder::Line* players = nullptr;

        for (const Recorder::Line& line : session.canvas.lines) {
            name = name == nullptr && line.text.starts_with("Tower") ? &line : name;
            players = players == nullptr && line.text == "23/24" ? &line : players;
        }

        CHECK(name != nullptr && players != nullptr);

        if (name != nullptr && players != nullptr) {
            const bool beside = std::abs(name->at.y - players->at.y) < 8.0f;

            CHECK(!beside || name->at.x + name->wide + 5.0f <= players->at.x);
        }
    }
}

// The lobby's rooms and its players show which one is selected.
void test_the_lobby_shows_its_selection() {
    for (const std::uint32_t way : {PRESS_LEFT | 0u, PRESS_RIGHT | 0u}) {
        Session session(kWideWidth);

        session.frame();
        session.open(OPENRAC_FRONT_LOBBY);
        settle(session);
        session.press(way);
        settle(session);
        const Area& box = session.canvas.marked;

        CHECK(box.w > 60.0f && box.h > 12.0f);
        CHECK(way == PRESS_LEFT ? box.x < kWideWidth * 0.2f : box.x > kWideWidth * 0.6f);
    }
}

// The map leaves room for the last rule and the goal, even beside two columns of names.
void test_full_loading_page() {
    // An ultrawide window uses the widest centred layout, as in the game host.
    for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
        Session session(width);
        World& world = session.world;
        openrac_front_state& state = world.state;

        state.stage = OPENRAC_FRONT_STAGE_LOADING;
        state.map_plan = 1;
        state.term_count = 8;
        put(world.terms[7].label, "Autospawn Weapons");
        put(world.terms[7].value, "Off");
        put(state.goal, "Turn the nodes on the map to your team's side. Each one earns bolts.");
        settle(session);
        CHECK(session.canvas.shows("Autospawn Weapons") && session.canvas.shows("Off"));

        std::array<openrac_front_person, 24> players{};

        // The distinguishing part is beyond the end of an ordinary truncated name.
        for (std::size_t n = 0; n < players.size(); ++n) {
            players[n].slot = static_cast<int>(n);
            put(players[n].name, "Guest Guest Guest Guest Guest" + std::to_string(n + 1));
        }

        state.people = players.data();
        state.people_count = static_cast<int>(players.size());
        settle(session);
        CHECK(session.canvas.shows("Autospawn Weapons") && session.canvas.shows("Off"));
        CHECK(session.canvas.shows("bolts.") && !collides(session.canvas));

        // The disc's emblem turns in the panel's lower corner.
        const Area body = frame_places(width).body;

        for (const Recorder::Line& line : session.canvas.lines) {
            CHECK(
                line.text.find("Guest") == std::string::npos
                || line.at.y + line.high < body.bottom() - 44.0f
            );
        }

        // The end of each name survives. A separate seat also distinguishes identical names.
        for (std::size_t n = 1; n <= players.size(); ++n) {
            const std::string number = std::to_string(n);
            const auto& lines = session.canvas.lines;

            CHECK(std::any_of(lines.begin(), lines.end(), [&](const Recorder::Line& line) {
                return line.text.ends_with("Guest" + number);
            }));
            CHECK(std::any_of(lines.begin(), lines.end(), [&](const Recorder::Line& line) {
                return line.text == number + " ";
            }));
        }
    }
}

// The winner's picture has a stand-in only while the model is missing.
void test_winner_picture() {
    Session session;

    session.world.state.stage = OPENRAC_FRONT_STAGE_RESULTS;
    settle(session);
    CHECK(session.canvas.winner_cup);
    session.canvas.model = true;
    session.frame();
    CHECK(!session.canvas.winner_cup);
}

// A guest sees the whole sign-in hint and cannot open invitations through an empty seat.
void test_guest_screens() {
    // The launcher hint used to lose its end on the two narrower screens.
    for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
        Session session(width);
        openrac_front_state& state = session.world.state;

        state.social = state.friend_count = 0;
        settle(session);
        CHECK(session.canvas.shows("Make a profile first"));
        state.stage = OPENRAC_FRONT_STAGE_ROOM;
        state.people_count = state.match.players = 2;
        settle(session);
        click_on(session, "Open slot");
        settle(session);
        CHECK(!session.front.popup_open());
        state.social = 1;
        settle(session);
        click_on(session, "Open slot");
        settle(session);
        CHECK(session.front.popup_open());
    }
}

// A device card leaves room for the default guest. An older client has room for its tag.
void test_lobby_names() {
    Session lobby(kNarrowWidth);

    put(lobby.world.people[0].name, "Guest Player");
    put(lobby.world.people[1].name, "Guest");
    put(lobby.world.people[1].tag, "A12B");
    lobby.world.people[1].platform = OPENRAC_FRONT_NO_CARD;
    settle(lobby);
    lobby.open(OPENRAC_FRONT_LOBBY);
    settle(lobby);
    CHECK(lobby.canvas.shows("Guest Player") && lobby.canvas.shows("#A12B"));

    // The focused name slides behind a clip instead of losing its last letters.
    put(lobby.world.people[0].name, "Guest Guest Guest Guest Guest");
    lobby.press(PRESS_SQUARE);
    settle(lobby);
    CHECK(lobby.canvas.shows("Guest Guest Guest Guest Guest"));
}

// A missing record says nothing about how often two players have met.
void test_player_details() {
    Session unknown;

    unknown.world.people[3].games = -1;
    unknown.world.people[3].powers = OPENRAC_FRONT_POWER_TEAM;
    unknown.world.state.match.team_play = 0;
    open_card(unknown, 3);
    CHECK(unknown.canvas.shows("No history available") && !unknown.canvas.shows("MOVE TEAM"));

    Session known;

    known.world.people[3].games = 0;
    known.world.people[3].powers = OPENRAC_FRONT_POWER_TEAM;
    open_card(known, 3);
    CHECK(known.canvas.shows("You have") && known.canvas.shows("MOVE TEAM"));

    // One press is enough between two teams. With more the card stays open.
    for (const int teams : {2, 8}) {
        Session move;

        move.world.state.match.teams = teams;
        move.world.people[3].powers = OPENRAC_FRONT_POWER_TEAM;
        open_card(move, 3);
        move.press(PRESS_RIGHT);
        move.press(PRESS_ACCEPT);
        CHECK(move.find(OPENRAC_FRONT_DO_ADMIN).id == OPENRAC_FRONT_POWER_TEAM);
        CHECK(move.front.popup_open() == (teams > 2));
    }
}

// With no phrases the player can still close the list, and Accept sends nothing.
void test_empty_quick_chat() {
    Session session;

    session.world.state.quick[0] = nullptr;
    settle(session);
    session.front.show(Popup::QUICK);
    settle(session);
    CHECK(session.canvas.shows("No quick messages"));
    session.press(PRESS_ACCEPT);
    CHECK(session.find(OPENRAC_FRONT_DO_SAY_QUICK).kind == 0);
    session.press(PRESS_BACK);
    CHECK(!session.front.popup_open());
}

// Long names keep out of each other's way on every screen.
void test_long_texts_stay_apart() {
    for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
        for (int screen = OPENRAC_FRONT_ONLINE; screen < OPENRAC_FRONT_SCREENS; ++screen) {
            if (screen == OPENRAC_FRONT_PAGE || !exists(screen)) {
                continue;
            }

            Session session(width);

            lengthen(session.world);
            session.world.state.stage =
                screen == OPENRAC_FRONT_STAGING   ? OPENRAC_FRONT_STAGE_ROOM
                : screen == OPENRAC_FRONT_LOADING ? OPENRAC_FRONT_STAGE_LOADING
                : screen == OPENRAC_FRONT_RESULTS ? OPENRAC_FRONT_STAGE_RESULTS
                                                  : OPENRAC_FRONT_STAGE_MENU;
            session.frame();

            if (session.world.state.stage == OPENRAC_FRONT_STAGE_MENU) {
                session.open(screen);
            }

            settle(session);
            CHECK(!collides(session.canvas));
        }
    }
}

// Rows that scroll end at the foot of their list, none of them cut in half.
void test_scrolled_rows_are_whole() {
    Session session;

    session.frame();
    session.open(OPENRAC_FRONT_SERVERS);
    settle(session);

    for (std::size_t n = 1; n < session.canvas.lines.size(); n += 2) {
        const Recorder::Line& line = session.canvas.lines[n];

        // The row after the last one is drawn too, wholly outside.
        if (line.clip && line.at.y < line.clip->bottom()) {
            CHECK(line.at.y >= line.clip->y);
            CHECK(line.at.y + theme::kSmall <= line.clip->bottom() + 1.0f);
        }
    }
}

// Keep all lists long enough to expose the thumb, even on the widest screen.
struct LongLists {
    std::array<openrac_front_person, 24> people{};
    std::array<openrac_front_result, 24> results{};
    std::array<openrac_front_server, 24> servers{};

    explicit LongLists(World& world) {
        for (std::size_t n = 0; n < people.size(); ++n) {
            people[n] = World::person(n + 1, OPENRAC_FRONT_ONLINE_NOW, "P" + std::to_string(n));
            people[n].team = static_cast<int>(n % 2);
            people[n].slot = static_cast<int>(n);
            results[n].person = people[n];
            results[n].team = people[n].team;
            servers[n] = world.servers.front();
            servers[n].key = n + 1;
        }

        for (auto& option : world.options) {
            option.page = 0;
        }

        for (auto& fact : world.facts) {
            fact.page = 0;
        }

        auto& state = world.state;

        state.friends = state.people = state.clan = people.data();
        state.results = results.data();
        state.servers = servers.data();
        state.friend_count = state.clan_count = state.people_count =
            static_cast<int>(people.size());
        state.match.players = state.match.most = state.people_count;
        state.result_count = state.server_count = state.people_count;
    }
};

// The first local player can end up last after the winning team and both headings.
void test_results_open_on_local_player() {
    for (const float width : {512.0f, 682.0f, 896.0f}) {
        Session session(width);
        LongLists lists(session.world);
        auto& state = session.world.state;

        state.stage = OPENRAC_FRONT_STAGE_RESULTS;
        state.match.team_play = 1;
        lists.results.back().won = 1;
        put(lists.results[1].person.name, "First");
        put(lists.results[22].person.name, "Local");
        state.result_focus = 23;
        settle(session);
        CHECK(session.canvas.shows("Local") && !session.canvas.shows("First"));
        CHECK(session.canvas.thumb.h > 0);

        // Each text comes after its shadow, which may hang over the edge.
        for (std::size_t n = 1; n < session.canvas.lines.size(); n += 2) {
            const Recorder::Line& line = session.canvas.lines[n];

            // The name in the list, and nothing of the other rows.
            if (line.text == "Local") {
                CHECK(line.clip && line.at.y >= line.clip->y);
                CHECK(line.clip && line.at.y + line.style.size <= line.clip->bottom() + 1.0f);
            }
        }

        for (int page = 0; page < 3; ++page) {
            session.press(PRESS_PAGE_UP);
            settle(session);
        }

        CHECK(session.canvas.shows("First") && !session.canvas.shows("Local"));

        for (int page = 0; page < 3; ++page) {
            session.press(PRESS_PAGE_DOWN);
            settle(session);
        }

        CHECK(session.canvas.shows("Local") && !session.canvas.shows("First"));
    }
}

// Checks every name and its shadow against the other seats, including the last row.
void check_loading_names(const Recorder& canvas, const openrac_front_state& state) {
    const Area body = frame_places(canvas.width()).body;
    std::vector<Area> names;
    int seat = 0;

    // Each foreground line follows its shadow. Tags and headings have their own lines.
    for (std::size_t n = 1; n < canvas.lines.size(); n += 2) {
        const Recorder::Line& line = canvas.lines[n];

        // Count only the test roster, in the order the room supplied.
        if (!line.text.starts_with("Guest ")) {
            continue;
        }

        CHECK(seat < state.people_count && line.text == state.people[seat].name);
        const Recorder::Line& shadow = canvas.lines[n - 1];

        const Area box{
            line.at.x,
            line.at.y,
            shadow.at.x - line.at.x + line.wide,
            shadow.at.y - line.at.y + line.high
        };
        CHECK(box.right() <= body.right() && box.bottom() <= body.bottom());
        CHECK(line.high >= theme::kSmall);

        // The original eight keep one column and full-size letters.
        if (state.people_count <= 8) {
            CHECK(line.high == theme::kBody && (names.empty() || box.x == names.front().x));
        }

        // A pair may share a row or a column, never both.
        for (const Area& other : names) {
            const Area overlap = intersect(box, other);

            CHECK(overlap.w == 0.0f || overlap.h == 0.0f);
        }

        names.push_back(box);
        ++seat;
    }

    CHECK(seat == state.people_count);
}

// Every size of roster fits with team marks or player icons, with and without the map plan.
void test_loading_roster() {
    // The native canvas centres the wide layout at 21:9. Also exercise the first wide width.
    for (const float width : {kNarrowWidth, 701.0f, kWideWidth}) {
        Session session(width);
        LongLists lists(session.world);
        auto& state = session.world.state;

        state.stage = OPENRAC_FRONT_STAGE_LOADING;
        lists.people.front().flags |= OPENRAC_FRONT_HOST;

        // Two digits distinguish the seats, including the names that fill the game's field.
        for (std::size_t n = 0; n < lists.people.size(); ++n) {
            // Short names also leave room for the tag.
            const std::string prefix = n % 2 == 0 ? "Guest " : "Guest WWWWWWW";

            put(lists.people[n].name, prefix + std::to_string(10 + n));
        }

        // Exercise both sides of the column break and every odd last row.
        for (int count = 1; count <= static_cast<int>(lists.people.size()); ++count) {
            state.people_count = count;
            state.match.players = count;

            // A plan competes with the rules and weapons for space beside the names.
            for (const int teams : {0, 1}) {
                state.map_plan = teams;
                state.match.team_play = teams;
                settle(session);
                CHECK(!collides(session.canvas));
                check_loading_names(session.canvas, state);
                CHECK(session.canvas.shows("WEAPONS"));
            }
        }
    }
}

// Checks that the mouse has to leave its resting place to take the selection back from the pad.
void switch_devices(Session& session) {
    const Area first = session.canvas.focus;

    CHECK(first.w > 0);
    const Point middle{first.middle_x(), first.middle_y()};
    Input pad;

    pad.seconds = 0.4f;
    pad.presses = pad.held = PRESS_DOWN;
    pad.has_pointer = true;
    pad.pointer = {first.x, middle.y};
    session.frame(pad);
    Input idle;

    idle.seconds = pad.seconds;
    session.frame(idle);
    const Area second = session.canvas.focus;

    CHECK(second.w > 0 && !second.contains(middle));
    Input mouse = idle;

    mouse.has_pointer = mouse.pointer_moved = true;
    mouse.device = Device::KEYBOARD;
    mouse.pointer = middle;
    session.frame(mouse);
    CHECK(session.canvas.focus.contains(middle));
    pad.pointer = middle;
    session.frame(pad);
    idle.has_pointer = true;
    idle.pointer = middle;
    session.frame(idle);
    const Point selected{second.middle_x(), second.middle_y()};

    CHECK(session.canvas.focus.contains(selected));

    // Even if the prompts switch, a small wobble over the previous row leaves the selection alone.
    for (const float offset : {1.0f, -1.0f, 0.0f}) {
        mouse.pointer.x = middle.x + offset;
        session.frame(mouse);
        CHECK(session.canvas.focus.contains(selected));
    }

    // Moving to the first quarter of the row is enough, without first leaving it.
    mouse.pointer.x = first.x + first.w * 0.25f;
    session.frame(mouse);
    CHECK(session.canvas.focus.contains(middle));
}

// Turn the wheel over the list, drag its thumb down and back, and release outside the list.
void scroll_and_drag(Session& session) {
    const Area start = session.canvas.thumb;

    CHECK(start.h > 0);
    Input mouse;

    mouse.seconds = 0.4f;
    mouse.device = Device::KEYBOARD;
    mouse.has_pointer = true;
    mouse.pointer = {start.middle_x(), start.middle_y()};
    mouse.wheel = -1;
    session.frame(mouse);
    const Area rolled = session.canvas.thumb;

    CHECK(rolled.y > start.y);
    mouse.wheel = 0;
    mouse.pointer.y = rolled.middle_y();
    mouse.pointer_down = mouse.pointer_pressed = true;
    session.frame(mouse);
    mouse.pointer_pressed = false;
    mouse.pointer_moved = true;
    mouse.pointer.y = kPictureHeight;
    session.frame(mouse);
    CHECK(session.canvas.thumb.y > rolled.y);
    mouse.pointer.y = 0;
    session.frame(mouse);
    CHECK(std::abs(session.canvas.thumb.y - start.y) < 1);
    mouse.pointer_released = true;
    mouse.pointer_down = false;
    session.frame(mouse);
    mouse.pointer_released = false;
    mouse.pointer.y = kPictureHeight;
    session.frame(mouse);
    CHECK(std::abs(session.canvas.thumb.y - start.y) < 1);
    CHECK(!session.front.popup_open());
}

// The host translates a right button press to Back without setting the left button bits.
void right_click(Session& session, int screen) {
    CHECK(session.front.screen() == screen);
    session.drop();
    Input right;

    right.device = Device::KEYBOARD;
    right.has_pointer = true;
    right.pointer = {session.canvas.focus.middle_x(), session.canvas.focus.middle_y()};
    right.presses = PRESS_BACK;
    session.frame(right);
    session.frame();

    if (screen == OPENRAC_FRONT_ONLINE) {
        CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_ONLINE).kind == OPENRAC_FRONT_DO_LEAVE_ONLINE);
    } else if (screen == OPENRAC_FRONT_STAGING || screen == OPENRAC_FRONT_COOP_STAGING) {
        CHECK(
            session.front.popup_open() && session.canvas.shows("Do you want to leave this game?")
        );
        CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_GAME).kind == 0);
    } else if (screen == OPENRAC_FRONT_RESULTS) {
        CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_GAME).kind == OPENRAC_FRONT_DO_LEAVE_GAME);
    } else {
        CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
        CHECK(!session.front.popup_open());
    }
}

// A left click chooses the row on release, exactly once.
void click_row(Session& session) {
    Input mouse;

    mouse.device = Device::KEYBOARD;
    mouse.has_pointer = true;
    mouse.pointer = {session.canvas.focus.middle_x(), session.canvas.focus.middle_y()};
    mouse.pointer_pressed = mouse.pointer_down = true;
    session.front.take_sounds();
    session.frame(mouse);
    CHECK(!(session.front.take_sounds() & SOUND_SELECT));
    mouse.pointer_pressed = mouse.pointer_down = false;
    mouse.pointer_released = true;
    session.frame(mouse);
    CHECK(session.front.take_sounds() & SOUND_SELECT);
    session.frame();
    CHECK(!(session.front.take_sounds() & SOUND_SELECT));
}

// Let the opening transition settle before reading the selected control.
void open_for_pointer(Session& session, int screen) {
    // Deadlocked's record has no selection; its ranking, the last tab, has one.
    session.front.memory().stat_tab = &look() == &kDeadlocked ? 3 : 0;
    session.frame();
    session.open(screen);
    Input idle;

    idle.seconds = 0.4f;
    session.frame(idle);
    session.frame(idle);
    session.frame(idle);

    // The lobby starts in its chat field. Square moves to the player list.
    if (screen == OPENRAC_FRONT_LOBBY) {
        session.press(PRESS_SQUARE);
        session.frame(idle);
    }
}

// Checks that a pad press cancels a pending click and a fresh click needs no movement.
void test_click_after_pad() {
    Session session;

    open_for_pointer(session, OPENRAC_FRONT_ONLINE);
    const Area first = session.canvas.focus;
    Input mouse;

    mouse.has_pointer = true;
    mouse.pointer = {first.middle_x(), first.middle_y()};
    mouse.pointer_pressed = true;
    mouse.pointer_down = true;
    session.frame(mouse);

    // Release over the original row after the pad has moved away.
    mouse.pointer_pressed = false;
    mouse.presses = PRESS_DOWN;
    session.frame(mouse);
    mouse.presses = 0;
    mouse.pointer_down = false;
    mouse.pointer_released = true;
    session.frame(mouse);
    CHECK(!session.canvas.focus.contains(mouse.pointer));
    CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);

    mouse.pointer_released = false;
    mouse.pointer_pressed = true;
    mouse.pointer_down = true;
    session.frame(mouse);
    CHECK(session.canvas.focus.contains(mouse.pointer));
}

// Every screen handles the same sequence with the actual list and focus geometry it draws.
void test_pointer_on_each_screen() {
    for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
        for (int screen = OPENRAC_FRONT_ONLINE; screen < OPENRAC_FRONT_SCREENS; ++screen) {
            if (screen == OPENRAC_FRONT_MAP_LOADS || !exists(screen)) {
                continue;  // nothing to point at
            }

            Session session(width);
            const LongLists lists(session.world);

            open_for_pointer(session, screen);
            switch_devices(session);

            // All twenty-four stand on Deadlocked's page at once, as a campaign's saves and
            // missions do.
            if (&look() != &kDeadlocked
                || (screen != OPENRAC_FRONT_STAGING && screen != OPENRAC_FRONT_COOP_HOST
                    && screen != OPENRAC_FRONT_COOP_STAGING)) {
                scroll_and_drag(session);
            }

            right_click(session, screen);
            Session click(width);

            open_for_pointer(click, screen);
            click_row(click);
        }
    }
}

// A page that does not fit is read to its end with the arrows, and its texts stay in the picture.
void test_a_long_page_scrolls() {
    for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
        Session session(width);

        session.world.state.stage = OPENRAC_FRONT_STAGE_MENU;
        session.frame();
        session.front.describe(described(long_page()));
        session.front.open_page(0);
        session.frame();
        const std::string_view help = "Leaves.";

        CHECK(!session.canvas.shows(help));
        int presses = 0;

        // The button at the end tells what it does once it is selected.
        while (presses < 100 && !session.canvas.shows(help)) {
            session.press(PRESS_DOWN);
            ++presses;
        }

        CHECK(presses > 40 && presses < 60);
        session.press(PRESS_ACCEPT);
        session.frame();
        CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
    }
}

// No order of presses, clicks and typed text breaks it, while lists change under the player.
void test_any_order_of_presses() {
    std::mt19937 random(20'261'222);
    const std::string rules = long_rules(9);

    for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
        Session session(width);
        openrac_front_state& state = session.world.state;
        const openrac_front_state whole = state;
        std::array<int, OPENRAC_FRONT_SCREENS> visits{};

        for (int n = 0; n < 30'000; ++n) {
            Input input;
            const auto roll = random() % 100;

            if (roll < 60) {
                input.presses = input.held = 1u << (random() % 21);
            } else if (roll < 70) {
                input.has_pointer = input.pointer_down = true;
                input.touch = roll < 65;
                input.pointer_pressed = roll % 2 == 0;
                input.pointer_released = !input.pointer_pressed;
                input.pointer =
                    {static_cast<float>(random() % 900) - 50.0f,
                     static_cast<float>(random() % 500) - 20.0f};
                input.wheel = static_cast<float>(random() % 7) - 3.0f;
            } else if (roll < 75) {
                input.typed = "ab\xC3\xA9 ";
                input.edits = 1u << (random() % 11);
                input.has_keyboard = true;
            }

            if (roll == 80) {
                session.open(static_cast<int>(random() % OPENRAC_FRONT_SCREENS));
            } else if (roll == 81) {
                state.stage = static_cast<int>(random() % 4) + 1;
                state.local = static_cast<int>(random() % 5 == 0);
            } else if (roll == 82) {
                state.notice.id = random() % 5;
                state.notice.kind = static_cast<int>(random() % 6);
                put(state.notice.accept, "OK");
            } else if (roll == 83) {
                // The lists shrink, down to nothing, and come back.
                state.game_count = static_cast<int>(random() % 41);
                state.people_count = static_cast<int>(random() % 9);
                state.friend_count = static_cast<int>(random() % 13);
                state.server_count = static_cast<int>(random() % 10);
                state.line_count = static_cast<int>(random() % 61);
                state.create_count = static_cast<int>(random() % 25);
                state.result_count = static_cast<int>(random() % 9);
                state.term_count = static_cast<int>(random() % 10);
            } else if (roll == 84) {
                const int stage = state.stage;

                state = whole;
                state.stage = stage;
            } else if (roll == 85) {
                session.front.describe(described(random() % 2 == 0 ? long_page() : quiet_page()));
            } else if (roll == 86) {
                session.front.forget_description();
            } else if (roll == 87) {
                show_rules(
                    state, random() % 3 == 0 ? 0 : static_cast<std::uint32_t>(n), rules.c_str()
                );
                state.rules.state = static_cast<int>(random() % 3);
                state.rules.review = static_cast<int>(random() % 2);
            }

            input.device = static_cast<Device>(random() % 4);
            session.frame(input);
            ++visits[static_cast<std::size_t>(session.front.screen())];
            openrac_front_command command;

            while (session.front.take(command)) {
                CHECK(
                    command.kind > OPENRAC_FRONT_DO_NOTHING
                    && command.kind <= OPENRAC_FRONT_DO_SERVER
                );
            }
        }

        for (int screen = OPENRAC_FRONT_ONLINE; screen < OPENRAC_FRONT_SCREENS; ++screen) {
            CHECK(visits[static_cast<std::size_t>(screen)] > 0 || !exists(screen));
        }
    }
}

}  // namespace

// A co-op campaign is found, joined, hosted and played from, and its room is its own screen.
// The game may begin with another screen than the online menu, which going back leaves.
void test_the_first_screen() {
    Session session;

    session.front.begin_at(OPENRAC_FRONT_COOP);
    settle(session);

    if (!exists(OPENRAC_FRONT_COOP)) {
        CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
        return;
    }

    CHECK(session.front.screen() == OPENRAC_FRONT_COOP);
    session.press(PRESS_BACK);
    CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_ONLINE).kind == OPENRAC_FRONT_DO_LEAVE_ONLINE);
}

void test_the_coop_campaign() {
    Session session;
    openrac_front_state& state = session.world.state;

    session.frame();
    session.open(OPENRAC_FRONT_COOP);

    if (!exists(OPENRAC_FRONT_COOP)) {
        CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
        return;
    }

    session.drop();
    settle(session);
    session.press(PRESS_CIRCLE);
    settle(session);
    CHECK(session.canvas.shows("ENTER A CODE"));
    Input typed;

    typed.typed = "k7rq";
    typed.has_keyboard = true;
    session.frame(typed);
    typed.typed = "";
    typed.edits = EDIT_ENTER;
    session.frame(typed);
    session.frame();
    const openrac_front_command join = session.find(OPENRAC_FRONT_DO_COOP_JOIN);

    CHECK(join.key == 0 && std::string_view(join.text) == "K7RQ");

    // Up and down stay among the options and their button, round and round; HOST GAME comes first.
    session.open(OPENRAC_FRONT_COOP_HOST);
    settle(session);

    // A long description of the difficulty must leave room for the joining instructions.
    std::string about;

    while (about.size() < sizeof state.coop.difficulty_about) {
        about += "More enemies and stronger opponents. ";
    }

    put(state.coop.difficulty_about, about);
    put(session.world.campaign_options.back().help, "Anyone with the code can join.");
    session.press(PRESS_UP);
    CHECK(session.canvas.shows("can join."));
    session.press(PRESS_DOWN);

    for (const std::uint32_t way : {PRESS_DOWN, PRESS_UP}) {
        for (int round = 0; round < 2; ++round) {
            for (int n = 0; n < state.coop.option_count; ++n) {
                session.press(way);
                session.drop();
                session.press(PRESS_RIGHT);
                CHECK(session.find(OPENRAC_FRONT_DO_COOP_STEP).kind == OPENRAC_FRONT_DO_COOP_STEP);
            }

            session.press(way);
            session.drop();
            session.press(PRESS_ACCEPT);
            CHECK(session.find(OPENRAC_FRONT_DO_COOP_HOST).kind == OPENRAC_FRONT_DO_COOP_HOST);
        }
    }

    session.drop();
    session.press(PRESS_CIRCLE);
    CHECK(session.find(OPENRAC_FRONT_DO_COOP_HOST).kind == OPENRAC_FRONT_DO_COOP_HOST);

    // The room follows, with a free seat until all are there.
    state.coop.room = 1;
    state.people_count = state.match.players = 1;
    state.match.most = 4;
    state.stage = OPENRAC_FRONT_STAGE_ROOM;
    settle(session);
    CHECK(session.front.screen() == OPENRAC_FRONT_COOP_STAGING);
    CHECK(session.canvas.shows("Code: K7RQ"));
    CHECK(session.canvas.shows("Open slot"));
    state.people_count = state.match.players = 4;
    settle(session);
    CHECK(!session.canvas.shows("Open slot"));
    session.drop();
    session.press(PRESS_START);
    CHECK(session.find(OPENRAC_FRONT_DO_START).kind == OPENRAC_FRONT_DO_START);

    // Out of the room the player is back at the list, not at the game they made.
    state.stage = OPENRAC_FRONT_STAGE_MENU;
    session.frame();
    CHECK(session.front.screen() == OPENRAC_FRONT_COOP);
}

// ---- Settings ----

namespace menu = openrac::frontend::menu;
namespace overlay = openrac::frontend::debug_overlay;

// Supplies the catalog with a long choice and a slider whose range starts above zero.
overlay::OnlineValue sample_value(menu::Id id, int part) {
    const auto kind = menu::entry(id).kind;
    overlay::OnlineValue value;

    // Use the same disabled switch in both looks.
    value.enabled = id != menu::Id::VSync;
    value.value = "By label (Nintendo pads)";

    // Each stick has three percentages followed by two switches.
    if (kind == menu::Kind::Slider || (kind == menu::Kind::Panel && part < 3)) {
        value.minimum = 80;
        value.maximum = 120;
        value.step = 5;
        value.current = 100;
    }

    return value;
}

// The controller shortcut returns to its own room. The pause menu owns Back during a match.
void test_settings_leave_the_room_alone() {
    Session session;
    auto& state = session.world.state;
    state.stage = OPENRAC_FRONT_STAGE_ROOM;
    settle(session);
    session.press(PRESS_SQUARE);
    CHECK(session.front.screen() == OPENRAC_FRONT_SETTINGS);
    session.press(PRESS_BACK);
    CHECK(session.front.screen() == OPENRAC_FRONT_STAGING);
    CHECK(!session.front.popup_open());
    CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_GAME).kind == 0);
    session.press(PRESS_R1);
    CHECK(session.front.popup_open() && session.canvas.shows("QUICK CHAT"));
    state.stage = OPENRAC_FRONT_STAGE_PAUSE;
    settle(session);
    CHECK(session.front.screen() == OPENRAC_FRONT_SETTINGS);
    session.drop();
    session.press(PRESS_BACK);
    CHECK(session.front.screen() == OPENRAC_FRONT_CLOSED);
    CHECK(session.find(OPENRAC_FRONT_DO_LEAVE_ONLINE).kind == 0);
}

// Reads the whole paragraph back from its wrapped lines. Every line has a shadow.
bool shows_help(const Recorder& canvas, std::string_view help) {
    // A tab name can also be the first word of the paragraph. Read from its end.
    for (auto it = canvas.lines.rbegin(); it != canvas.lines.rend() && !help.empty(); ++it) {
        // Labels and values have their own clip.
        if (!it->clip && !it->text.empty() && help.ends_with(it->text)) {
            help.remove_suffix(it->text.size());

            // The space at a line break takes no room.
            if (help.ends_with(' ')) {
                help.remove_suffix(1);
            }
        }
    }

    return help.empty();
}

// Each settings demo opens on its own catalog rows, even when a preceding tab is absent.
void test_settings_demos() {
    struct Demo {
        const char* screen;
        menu::Id first;
    };

    // A device without enhanced graphics has no Enhanced tab.
    const auto read = [](menu::Id id, int part) {
        auto value = sample_value(id, part);
        value.shown = menu::entry(id).tab != menu::Tab::Enhanced;
        return value;
    };

    // The tab labels change with the disc language, the demo names stay the same.
    for (int language = 1; language <= kLanguages; ++language) {
        openrac_say_in(language);

        for (const Demo demo :
             {Demo{"settings-graphics", menu::Id::FullScreen},
              Demo{"settings-game", menu::Id::Language},
              Demo{"settings-controls", menu::Id::ControlsFile}}) {
            Session session;
            overlay::OnlineSettings settings;
            auto& state = session.world.state;

            session.frame();
            session.open(OPENRAC_FRONT_SETTINGS);
            state.setting_demo = demo.screen;
            settings.fill(state, menu::kEverywhere, read);
            session.frame();

            // Only the first frame asks for a tab. Shoulder buttons work from then on.
            state.setting_demo = nullptr;
            state.setting_start = 0;
            settle(session);
            CHECK(shows_help(session.canvas, openrac_say(menu::entry(demo.first).help)));
            const int page = session.front.memory().setting_tab;
            session.press(PRESS_L1);
            CHECK(session.front.memory().setting_tab == page - 1);
        }
    }

    openrac_say_in(1);
}

// Walks every catalog tab and row, including those normally hidden by a device or another option.
void check_settings(float width) {
    Session session(width);
    auto& state = session.world.state;
    overlay::OnlineSettings settings;
    const int first = state.setting_page_count;
    settings.fill(state, menu::kEverywhere, sample_value);
    session.frame();
    // F opens the page and E moves to the next tab.
    session.press(key_press(0x09));
    CHECK(session.front.screen() == OPENRAC_FRONT_SETTINGS);

    for (int page = 0; page < first; ++page) {
        session.press(key_press(0x08));
    }

    int page = first;

    for (int i = 0; i < state.setting_count; ++i) {
        const auto& row = state.settings[i];

        // The list skips headings and starts each tab on its first setting.
        if (row.page < first || row.kind == OPENRAC_FRONT_OPTION_HEADING) {
            continue;
        }

        if (row.page != page) {
            session.press(PRESS_R1);
            page = row.page;
        }

        settle(session);
        CHECK(session.canvas.shows(row.label));
        CHECK(session.canvas.shows(row.value));
        CHECK(lines_outside(session, OPENRAC_FRONT_SETTINGS) == 0);
        CHECK(clear_of_the_marks(session.canvas));

        if (!shows_help(session.canvas, row.help)) {
            std::fprintf(stderr, "missing help at %.0f for %s\n", width, row.label);
            CHECK(false);
        }

        // The contract must also hold the full translation, including restart instructions.
        if (row.kind != OPENRAC_FRONT_OPTION_ACTION) {
            const int index = (row.id - OPENRAC_FRONT_WINDOW_SETTING) / overlay::kStickRows;
            const auto& entry = menu::entry(static_cast<menu::Id>(index));
            CHECK(row.help == std::string_view(openrac_say(entry.help)));
        }

        // Disabled settings have help but must never send a command.
        if (!row.enabled) {
            CHECK(!settings.accepts(row.id));
            session.press(PRESS_ACCEPT);
            CHECK(session.find(OPENRAC_FRONT_DO_SETTING).kind == 0);
        }

        session.press(PRESS_DOWN);
    }
}

// All translations of the window's options must fit above or beside the help.
void test_settings_fit() {
    for (int language = 1; language <= kLanguages; ++language) {
        openrac_say_in(language);

        for (const float width : {kNarrowWidth, kWideWidth, look().widest}) {
            check_settings(width);
        }
    }

    openrac_say_in(1);
}

// Each editor sends its catalog id, and the final action needs an explicit selection.
void test_setting_commands() {
    Session session;
    overlay::OnlineSettings settings;
    auto& state = session.world.state;
    state.setting_count = state.setting_page_count = 0;
    settings.fill(state, menu::kEverywhere, sample_value);
    session.frame();
    session.press(PRESS_SQUARE);
    const int step = OPENRAC_FRONT_DO_SETTING;
    int page = 0;

    for (int i = 0; i < state.setting_count; ++i) {
        const auto& row = state.settings[i];

        if (row.page != page) {
            session.press(PRESS_R1);
            page = row.page;
        }

        if (row.kind == OPENRAC_FRONT_OPTION_HEADING) {
            continue;
        }

        settle(session);
        session.press(PRESS_RIGHT);
        auto command = session.find(step);

        if (row.kind == OPENRAC_FRONT_OPTION_ACTION) {
            CHECK(command.kind == 0);
            CHECK(i == state.setting_count - 1);
            session.press(PRESS_ACCEPT);
            command = session.find(step);
        }

        if (row.enabled) {
            CHECK(command.kind == step && command.id == row.id && settings.accepts(row.id));

            if (row.kind == OPENRAC_FRONT_OPTION_SLIDER) {
                CHECK(command.share == row.share + row.step);
                const auto sample = sample_value(menu::Id::GameplayFov, 0);
                CHECK(
                    overlay::online_percent(sample, command.share) == sample.current + sample.step
                );
            } else {
                CHECK(command.value == 1);
            }
        } else {
            CHECK(command.kind == 0);
        }

        session.press(PRESS_DOWN);
    }
}

// Presses a visible word, starting with the prompts at the foot of the screen.
void click_setting(Session& session, Device device, std::string_view word) {
    for (auto it = session.canvas.lines.rbegin(); it != session.canvas.lines.rend(); ++it) {
        // Some looks follow the row name with a colon.
        if (it->text.starts_with(word)) {
            session.click({it->at.x + it->wide * 0.5f, it->at.y + it->high * 0.5f}, device);
            return;
        }
    }

    CHECK(false);
}

// Checks that the third row sends the same team numbers that the room offers.
void test_wide_team_picker() {
    // An eight-seat room, the first extra colour and the full set of twelve.
    for (const int teams : {8, 9, 12}) {
        Session session;
        auto& state = session.world.state;

        state.stage = OPENRAC_FRONT_STAGE_ROOM;
        state.match.teams = teams;
        state.match.most = teams;
        put(state.match.team_names[8], "Ivory");
        put(state.match.team_names[11], "Lilac");
        settle(session);
        session.front.show(Popup::PICKER);
        settle(session);
        CHECK(session.canvas.shows("Ivory") == (teams >= 9));
        CHECK(session.canvas.shows("Lilac") == (teams == 12));

        // The last cell belongs to the first local player.
        if (teams > 8) {
            click_setting(session, Device::KEYBOARD, state.match.team_names[teams - 1]);
            const auto command = session.find(OPENRAC_FRONT_DO_TEAM);

            CHECK(command.kind == OPENRAC_FRONT_DO_TEAM);
            CHECK(command.id == 0 && command.value == teams - 1);
        }
    }
}

// Both pointing devices can enter, operate each editor, change tabs and go back without a pad.
void test_settings_pointer() {
    for (const Device device : {Device::KEYBOARD, Device::TOUCH}) {
        Session session;
        overlay::OnlineSettings settings;
        auto& state = session.world.state;
        state.setting_count = state.setting_page_count = 0;
        settings.fill(state, menu::kEverywhere, sample_value);
        settle(session);
        click_setting(session, device, "SETTINGS");
        settle(session);
        CHECK(session.front.screen() == OPENRAC_FRONT_SETTINGS);

        // Clicking a switch and a choice both advance by one.
        const int step = OPENRAC_FRONT_DO_SETTING;
        for (const char* word : {"FULL SCREEN", "DISPLAY MODE"}) {
            click_setting(session, device, word);
            const auto command = session.find(step);
            CHECK(command.kind == step && command.value == 1);
        }

        // The field of view track ends just before the percentage.
        for (const auto& line : session.canvas.lines) {
            if (line.text == "100%") {
                const float before = 20.0f;
                session.click({line.at.x - before, line.at.y + line.high * 0.5f}, device);
                break;
            }
        }

        openrac_front_command drag{};
        openrac_front_command release{};
        CHECK(session.front.take(drag) && drag.kind == step);
        CHECK(drag.value == OPENRAC_FRONT_SLIDER_DRAG && drag.share > 0.5f);
        CHECK(session.front.take(release) && release.kind == step);
        CHECK(release.id == drag.id && release.value == OPENRAC_FRONT_SLIDER_RELEASE);
        click_setting(session, device, "GAME");
        settle(session);
        CHECK(session.canvas.shows("LANGUAGE"));
        click_setting(session, device, "BACK");
        settle(session);
        CHECK(session.front.screen() == OPENRAC_FRONT_ONLINE);
    }
}

// Runs every test in the look there is now.
void test_all() {
    test_tab_centres();
    test_screen_key_centres();
    test_prompt_centres();
    test_settings_leave_the_room_alone();
    test_settings_demos();
    test_setting_commands();
    test_settings_pointer();
    test_settings_fit();
    test_the_screen_follows_the_stage();
    test_back();
    test_back_without_a_server();
    test_leaving_a_room_is_asked();
    test_a_notice_is_answered_once();
    test_a_wait_blocks_the_screen();
    test_push_to_talk();
    test_the_talk_button_turns_voice_on();
    test_the_keyboards_keys();
    test_talking_leaves_the_chat();
    test_the_chat_key_starts_typing();
    test_a_maps_two_names();
    test_a_long_version_keeps_its_label();
    test_an_admins_powers();
    test_an_admins_act_has_a_reason();
    test_a_moderator_bans_for_a_week_at_most();
    test_voice_trouble_is_said();
    test_names_carry_their_tag();
    test_away_mark();
    test_a_report_is_shared_only_when_asked();
    test_a_new_game_names_its_map();
    test_a_prompt_sends_its_text();
    test_an_invitation_is_answered_anywhere();
    test_the_clan_page();
    test_a_leaders_card();
    test_the_ranking_changes_its_board();
    test_a_long_welcome_slides();
    test_a_servers_message_asks_for_no_words();
    test_a_long_text_is_cut_whole();
    test_a_servers_page();
    test_a_page_keeps_what_the_player_set();
    test_a_servers_page_takes_text();
    test_a_servers_page_in_a_room();
    test_a_long_page_scrolls();
    test_loading();
    test_the_first_screen();
    test_the_coop_campaign();
    test_solo_start(kWideWidth);
    test_every_screen_draws();
    test_local_play();
    test_a_local_profile();
    test_every_local_screen_draws();
    test_rules_are_accepted_once();
    test_rules_that_are_not_there();
    test_long_rules_scroll();
    test_rules_before_the_menus();
    test_every_rules_box_draws();
    test_a_new_profile();
    test_a_name_from_the_website();
    test_a_profile_comes_back();
    test_the_ways_past_a_profile();
    test_the_profiles_settings();
    test_profile_pad_after_mouse();
    test_profile_shortcuts();
    test_profile_names();
    test_slow_profile();
    test_profile_walk();
    test_restore_errors();
    test_restore_refusals();
    test_website_refusals();
    test_code_survives_stage_change();
    test_opening_timeout();
    test_profile_devices();
    test_profile_mouse();
    test_website_keyboard();
    test_website_back();
    test_locked_profile();
    test_website_expiry();
    test_wait_for_code();
    test_password_limit();
    test_confirmation_focus();
    test_profile_tab();
    test_forget_recovery();
    test_recovery_help();
    test_recovery_length();
    test_server_profile_action();
    test_a_code_to_look_at();
    test_who_needs_on_screen_keys();
    test_every_profile_box_draws();
    test_a_players_own_servers();
    test_long_texts_stay_apart();
    test_the_selection_covers_nothing();
    test_the_selection_covers_nothing_in_popups();
    test_a_record_has_no_selection();
    test_columns_keep_a_gap();
    test_a_game_keeps_its_name_clear();
    test_the_lobby_shows_its_selection();
    test_scrolled_rows_are_whole();
    test_click_after_pad();
    test_pointer_on_each_screen();
    test_any_order_of_presses();
}

// Runs the shared screen tests and the checks specific to each layout.
int main() {
    test_wide_team_picker();
    test_results_have_one_size();
    test_results_keep_their_rows_on_touch();
    test_loading_roster();
    test_all();

    // Deadlocked's screens stand in other places and grow further.
    use_look(kDeadlocked);
    test_solo_start(kNarrowWidth);
    test_results_open_on_local_player();
    test_full_loading_page();
    test_guest_screens();
    test_lobby_names();
    test_player_details();
    test_empty_quick_chat();
    test_winner_picture();
    test_all();

    return openrac::test::result();
}
