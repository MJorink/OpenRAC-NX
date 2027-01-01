// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Size Matters' built-in keyboard and mouse (game/rac5/keyboard_mouse) loaded as the port loads
// it, against a host table of the test's own: where the game is decides what the keys press; the
// mouse turns the game's cameras by an angle; the number keys and the wheel take the Quick
// Select's items; and nothing the devices do between two of the game's reads of its pad is lost.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <numbers>
#include <string>
#include <vector>

#include "game/common/keyboard_mouse/kbm.hpp"
#include "game/common/mods.h"
#include "game/rac5-ntsc/host/game_state.h"
#include "game/rac5-ntsc/host/key_caps.h"
#include "game/rac5-ntsc/host/look.h"
#include "game/rac5-ntsc/host/menu_mouse.h"
#include "game/rac5/keyboard_mouse/keyboard_mouse.h"
#include "game/rac5/keyboard_mouse/places.hpp"
#include "openrac/game_host.h"
#include "openrac/openrac_mod.h"
#include "platform/gyro.h"

#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c);                    \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (0)

namespace openrac::mods {

// Takes an overlay's activity predicate; these checks draw no overlay.
void set_builtin_overlay_activity(openrac_mod*, bool (*)()) {}

}  // namespace openrac::mods

// The turn the gyro makes in the next blank, 0 for none.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
float g_gyro = 0.0f;
// Whether the keyboard and mouse were used last.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
bool g_on_keys = true;

namespace openrac::frontend {

// Answers g_on_keys.
bool keyboard_mouse_in_use() {
    return g_on_keys;
}

// No text entry is up.
bool typing() {
    return false;
}

// What the settings hand to the port; the checks do not read it.
void set_prompt_keys(const std::string*, int) {}

void set_prompt_device(int) {}

void set_mouse_with_gamepad(bool) {}

void set_gyro_options(const openrac::platform::GyroOptions&) {}

// Gives the turn that the check set.
bool gyro_turn(float& yaw, float& pitch) {
    yaw = g_gyro;
    pitch = 0.0f;
    return g_gyro != 0.0f;
}

// Gives no turn waiting to be read.
void pending_gyro(float& yaw, float& pitch) {
    yaw = pitch = 0.0f;
}

}  // namespace openrac::frontend

// The game's side (rac5-ntsc/host), as the checks set it.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
rac5_look_fn g_look = nullptr;   // the cameras' question that the mod answers
const char* g_context = "foot";  // where the game is, as touch.c would say
std::array<std::int32_t, RAC5_QUICK_SELECT_SLOTS> g_slots{11, 12, 0, 14, 0, 0, 0, 18};
std::int32_t g_held = 11;           // the item in the hero's hand
std::vector<std::int32_t> g_asked;  // the items asked for
bool g_may = true;                  // whether he may change his weapon
std::array<float, 2> g_pointer{};   // the menus' pointer as the mod gave it
bool g_pointer_inside = false;      // whether it counts, and whether it moved
bool g_pointer_moved = false;
int g_under = RAC5_MENU_NO_LIST;                  // what the lists found under it
std::array<std::string, RAC5_KEY_CAPS> g_labels;  // the keys in place of the texts' buttons

// The game's touch hook: it answers `g_context`, or fails when there is none.
extern "C" int (*openrac_game_touch)(const char**, const char* [OPENRAC_TOUCH_HINTS_MAX]) =
    [](const char** context, const char* [OPENRAC_TOUCH_HINTS_MAX]) {
        *context = g_context;
        return g_context != nullptr ? 0 : -1;
    };

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

extern "C" {

// Keeps the mod's answer.
void rac5_look_set_source(rac5_look_fn source) {
    g_look = source;
}

// Gives the slots and the hand.
int rac5_quick_select(std::int32_t slots[RAC5_QUICK_SELECT_SLOTS], std::int32_t* held) {
    std::copy(g_slots.begin(), g_slots.end(), slots);
    *held = g_held;
    return 1;
}

// Notes the pointer.
void rac5_menu_pointer(int inside, int moved, int /*clicked*/, float x, float y) {
    g_pointer_inside = inside != 0;
    g_pointer_moved = moved != 0;
    g_pointer = {x, y};
}

// Notes the keys shown.
void rac5_key_labels(const char* const labels[RAC5_KEY_CAPS]) {
    std::copy(labels, labels + RAC5_KEY_CAPS, g_labels.begin());
}

// He does not see through his own eyes.
int rac5_looks_around(int /*player*/) {
    return 0;
}

int rac5_steps_a_second() {
    return 30;
}

// Says what the check put under it.
int rac5_menu_under_pointer(void) {
    return g_under;
}

// Notes the item asked for.
int rac5_equip(std::int32_t item) {
    g_asked.push_back(item);
    return g_may ? 1 : 0;
}
}

namespace {

// USB HID key codes of the keys the checks press.
constexpr int kKeyA = 4;
constexpr int kKeyC = 6;
constexpr int kKeyQ = 20;
constexpr int kKeyW = 26;
constexpr int kKeySpace = 44;
constexpr int kKeyEnter = 40;
constexpr int kKeyEscape = 41;
constexpr int kKeyShift = 225;
constexpr int kDigit2 = 31;
constexpr int kDigit3 = 32;

// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
std::string g_game = "rac5";     // the game that the host says it is
bool g_gyro_on = false;          // the gyro's setting
openrac_input g_input{};         // this blank's keys and mouse
openrac_pad_fn g_pad = nullptr;  // the mod's pad callback and its pointer
void* g_pad_user = nullptr;
openrac_frame_fn g_frame = nullptr;  // the mod's callback after each blank and its pointer
void* g_frame_user = nullptr;
int g_capture = -1;         // the mouse capture asked last, -1 for none
std::uint32_t g_taken = 0;  // the devices the mod took
openrac_api g_api{};        // the host table, which the mod keeps

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

// Returns the settings: every bind its default, the cursor captured, both sensitivities 1.
const char* setting_string(openrac_mod*, const char* key) {
    // Every bind is its default key.
    for (const kbm::ActionInfo& a : kbm::kActions) {
        // The action named by `key` gives its default.
        if (std::strcmp(a.key, key) == 0) {
            return a.fallback;
        }
    }

    // The gyro as the check has it.
    if (std::strcmp(key, "gyro") == 0) {
        return g_gyro_on ? "always" : "off";
    }

    return std::strcmp(key, "camera_tilt") == 0 ? "hold" : "";
}

// Returns the host table the mod loads with.
openrac_api make_api() {
    openrac_api api{};

    api.size = sizeof api;
    api.api_major = OPENRAC_MOD_API_MAJOR;
    api.api_minor = OPENRAC_MOD_API_MINOR;
    api.game = g_game.c_str();
    api.version = "ntsc";
    api.openrac_version = "0.0.0";
    api.platform = "test";
    api.log = [](openrac_mod*, int, const char*) {
    };
    api.fail = [](openrac_mod*, const char*) {
    };
    api.setting_bool = [](openrac_mod*, const char* key) {
        return std::strcmp(key, "key_prompts") == 0 || std::strcmp(key, "capture_cursor") == 0
                       || std::strcmp(key, "menu_mouse") == 0
                   ? 1
                   : 0;
    };
    api.setting_int = [](openrac_mod*, const char*) {
        return std::int64_t{0};
    };
    api.setting_float = [](openrac_mod*, const char* key) {
        return std::strncmp(key, "mouse_sensitivity", 17) == 0 ? 1.0 : 0.0;
    };
    api.setting_string = setting_string;
    api.on_pad = [](openrac_mod*, openrac_pad_fn fn, void* user) {
        g_pad = fn;
        g_pad_user = user;
        return 0;
    };
    api.on_frame = [](openrac_mod*, openrac_frame_fn fn, void* user) {
        g_frame = fn;
        g_frame_user = user;
        return 0;
    };
    api.on_settings = [](openrac_mod*, openrac_frame_fn, void*) {
        return OPENRAC_HOOK_OK;
    };
    api.relocate_data = [](openrac_gaddr a) {
        return a;
    };
    api.input = []() -> const openrac_input* {
        return &g_input;
    };
    api.take_input = [](openrac_mod*, std::uint32_t devices) {
        g_taken |= devices;
        return 0;
    };
    api.capture_mouse = [](openrac_mod*, int capture) {
        g_capture = capture;
    };
    api.play_status = [](openrac_play_status*) {
        return OPENRAC_HOOK_UNKNOWN;
    };

    return api;
}

// Loads the mod with the test's host table; returns what load returned.
int load() {
    g_api = make_api();
    g_asked.clear();
    return openrac::keyboard_mouse::load(&g_api, reinterpret_cast<openrac_mod*>(1));
}

// A blank in which the devices do what `set` says; the window has the keyboard and the mouse.
template <class Set>
void blank(Set set) {
    const std::uint32_t t = g_input.tick + 1;

    g_input = openrac_input{};
    g_input.size = sizeof g_input;
    g_input.tick = t;
    g_input.focused = 1;
    g_input.captured = 1;
    set(g_input);
    g_frame(g_frame_user);
}

// The pad report the mod writes: the buttons (pressed is 0) and the sticks.
struct Report {
    std::array<std::uint8_t, 18> bytes{};  // the report's bytes, as the game reads them

    // Returns whether `button` is pressed.
    [[nodiscard]] bool held(std::uint16_t button) const {
        return ((bytes[0] | (bytes[1] << 8)) & button) == 0;
    }
};

// Returns the report the mod writes over an idle pad (no button, sticks centred).
Report read_pad() {
    Report r;

    r.bytes[0] = r.bytes[1] = 0xFF;
    r.bytes[2] = r.bytes[3] = r.bytes[4] = r.bytes[5] = 0x80;
    g_pad(g_pad_user, 0, r.bytes.data(), static_cast<int>(r.bytes.size()));

    return r;
}

// A frame of the game: two blanks in which `key` is held, and its read of the pad.
Report hold(int key) {
    const auto down = [key](openrac_input& in) {
        in.keys[key] = OPENRAC_KEY_HELD;
    };

    blank(down);
    blank(down);

    return read_pad();
}

// A frame of the game without any device.
Report rest() {
    blank([](openrac_input&) {});
    blank([](openrac_input&) {});

    return read_pad();
}

// What a camera of the game's is told to do now.
rac5_look ask() {
    rac5_look look{RAC5_LOOK_SPEED, 0, 0};

    g_look(0, &look);

    return look;
}

// 65536ths of a whole turn in radians.
float radians(int parts) {
    return static_cast<float>(parts) * 2.0f * std::numbers::pi_v<float> / 65536.0f;
}

// Checks which keys and buttons each of the game's places stands for.
void contexts() {
    // Each place in which the hero moves.
    for (const char* play : {"foot", "foot_strafe", "giant_clank", "hoverboard", "default"}) {
        CHECK(kbm5::context_of(play) == kbm::Context::Play);
    }

    CHECK(kbm5::context_of("menu") == kbm::Context::Menu);
    CHECK(kbm5::context_of("front_end") == kbm::Context::Menu);
    CHECK(kbm5::context_of("vendor") == kbm::Context::Vendor);
    CHECK(kbm5::context_of("cutscene") == kbm::Context::Cutscene);
    CHECK(kbm5::context_of(nullptr) == kbm::Context::Cutscene);
}

// Loads only on Size Matters, and takes the keyboard, the mouse and the cameras.
void loading() {
    g_game = "rac3";
    CHECK(load() != 0);
    g_game = "rac5";
    CHECK(load() == 0);
    CHECK(g_taken == (OPENRAC_INPUT_KEYBOARD | OPENRAC_INPUT_MOUSE));
    CHECK(g_look != nullptr && g_pad != nullptr && g_frame != nullptr);
}

// The keys in play, with the shoulder buttons' other jobs, in the menus and in a film.
void keys() {
    CHECK(load() == 0);
    g_context = "foot";
    CHECK(hold(kKeyW).bytes[5] < 0x40);
    CHECK(g_capture == 1);
    CHECK(hold(kKeyA).bytes[4] < 0x40);
    CHECK(hold(kKeySpace).held(kbm::kCross));
    CHECK(hold(kKeyC).held(kbm::kR1));
    CHECK(hold(kKeyShift).held(kbm::kL2));
    CHECK(hold(kKeyEscape).held(kbm::kStart));

    // The layout in which the hero always strafes.
    g_context = "foot_strafe";
    CHECK(hold(kKeyC).held(kbm::kR2));
    CHECK(!hold(kKeyC).held(kbm::kR1));
    CHECK(!hold(kKeyShift).held(kbm::kL2));

    // The key that brings the camera behind him taps the button that he looks with.
    blank([](openrac_input& in) { in.keys[kKeyQ] = OPENRAC_KEY_HELD | OPENRAC_KEY_PRESSED; });
    CHECK(read_pad().held(kbm::kL2));
    CHECK(!hold(kKeyQ).held(kbm::kL2));

    // In a menu the cursor is free, Enter confirms and Escape goes back.
    g_context = "menu";
    rest();
    CHECK(g_capture == 0);
    CHECK(hold(kKeyEnter).held(kbm::kCross));
    CHECK(hold(kKeyEscape).held(kbm::kTriangle));

    // Every key that skips a film is Start.
    g_context = "cutscene";
    rest();
    CHECK(hold(kKeyEnter).held(kbm::kStart));
    CHECK(hold(kKeyEscape).held(kbm::kStart));
}

// A key tapped and a wheel's notch in the first of two blanks reach the game, once.
void between_two_reads() {
    CHECK(load() == 0);
    g_context = "foot";
    rest();
    blank([](openrac_input& in) { in.keys[kKeySpace] = OPENRAC_KEY_PRESSED; });
    blank([](openrac_input&) {});
    CHECK(read_pad().held(kbm::kCross));
    // The game reads again before the next blank: the same pad.
    CHECK(read_pad().held(kbm::kCross));
    CHECK(!rest().held(kbm::kCross));

    blank([](openrac_input& in) { in.wheel_y = -1.0f; });
    blank([](openrac_input&) {});
    read_pad();
    CHECK(g_asked == std::vector<std::int32_t>{12});
    rest();
    CHECK(g_asked.size() == 1);
}

// The mouse turns the follow camera by its whole motion, to the right and down, once.
void follow_camera() {
    CHECK(load() == 0);
    g_context = "foot";

    // No camera has asked yet: the mouse is the right stick.
    blank([](openrac_input& in) { in.mouse_dx = 20.0f; });
    blank([](openrac_input&) {});
    CHECK(read_pad().bytes[2] > 0x80);

    // The camera runs: the stick stays at rest and the camera gets the angle.
    ask();

    int left = 0;
    int down = 0;

    // Two seconds of a slow mouse, whose steps are smaller than a part of a turn is wide.
    for (int i = 0; i < 60; ++i) {
        blank([](openrac_input& in) {
            in.mouse_dx = 1.3f;
            in.mouse_dy = 0.1f;
        });
        blank([](openrac_input& in) { in.mouse_dx = 1.3f; });
        CHECK(read_pad().bytes[2] == 0x80);
        const rac5_look look = ask();

        left += look.left;
        down += look.down;
    }

    CHECK(std::abs(radians(left) + 120.0f * 1.3f * kbm::kRadiansPerPixel) < 0.001f);
    CHECK(std::abs(radians(down) - 60.0f * 0.1f * kbm::kRadiansPerPixel) < 0.001f);

    // Taken once.
    CHECK(ask().left == 0);
}

// The gyro's turn of every blank reaches the camera, without the mouse.
void gyro() {
    g_gyro_on = true;
    CHECK(load() == 0);
    g_context = "foot";
    ask();
    g_gyro = 0.05f;
    rest();
    g_gyro = 0.0f;
    CHECK(std::abs(radians(ask().left) - 0.1f) < 0.001f);
    g_gyro_on = false;
}

// The number keys take their slot's item; an empty slot and the item in hand ask for nothing.
void weapons() {
    CHECK(load() == 0);
    g_context = "foot";
    rest();
    const auto press = [](int key) {
        blank([key](openrac_input& in) { in.keys[key] = OPENRAC_KEY_HELD | OPENRAC_KEY_PRESSED; });
        blank([](openrac_input&) {});
        read_pad();
    };

    press(kDigit3);
    CHECK(g_asked.empty());
    press(kDigit2);
    CHECK(g_asked == std::vector<std::int32_t>{12});

    // Not on a skyboard.
    g_context = "hoverboard";
    rest();
    press(kDigit2);
    CHECK(g_asked.size() == 1);
}

// The buttons in the texts are the keys that press them where the game is, and the game's own again
// on the gamepad.
void labels() {
    CHECK(load() == 0);
    g_context = "foot";
    rest();
    CHECK((g_labels == std::array<std::string, RAC5_KEY_CAPS>{"SPACE", "F", "RMB", "LMB"}));
    g_context = "menu";
    rest();
    CHECK(g_labels[0] == "ENTER" && g_labels[2] == "BACK\nSPACE");
    g_on_keys = false;
    rest();
    CHECK(g_labels[0].empty() && g_labels[3].empty());
    g_on_keys = true;
}

// The pointer goes to the lists in the game's pixels; a click on the row or without a list is
// Cross, and one beside the rows is nothing until its button is up.
void menus() {
    CHECK(load() == 0);
    g_context = "menu";
    const auto point = [](float x, float y, bool down, bool pressed) {
        const auto set = [=](openrac_input& in) {
            in.captured = 0;
            in.pointer_inside = 1;
            in.pointer_x = x;
            in.pointer_y = y;
            in.mouse_held = down ? OPENRAC_MOUSE_LEFT : 0;
            in.mouse_pressed = pressed ? OPENRAC_MOUSE_LEFT : 0;
        };

        blank(set);
        return read_pad();
    };

    point(0.5f, 0.25f, false, false);
    CHECK(g_pointer_inside && g_pointer_moved);
    CHECK(g_pointer[0] == 240.0f && g_pointer[1] == 32.0f);
    point(0.5f, 0.25f, false, false);
    CHECK(!g_pointer_moved);

    // Without a list a click is Cross as it always was, as on the row.
    for (const int under : {RAC5_MENU_NO_LIST, RAC5_MENU_ROW}) {
        g_under = under;
        CHECK(point(0.5f, 0.25f, true, true).held(kbm::kCross));
        CHECK(!point(0.5f, 0.25f, false, false).held(kbm::kCross));
    }

    g_under = RAC5_MENU_BESIDE;
    CHECK(!point(0.5f, 0.25f, true, true).held(kbm::kCross));
    // The button still down as the pointer comes over a row.
    g_under = RAC5_MENU_ROW;
    CHECK(!point(0.5f, 0.5f, true, false).held(kbm::kCross));
    CHECK(!point(0.5f, 0.5f, false, false).held(kbm::kCross));
    CHECK(point(0.5f, 0.5f, true, true).held(kbm::kCross));

    // In play there is no pointer.
    g_context = "foot";
    rest();
    CHECK(!g_pointer_inside);
}

}  // namespace

int main() {
    contexts();
    loading();
    keys();
    between_two_reads();
    follow_camera();
    gyro();
    weapons();
    labels();
    menus();
    std::puts("keyboard-mouse rac5: all passed");

    return 0;
}
