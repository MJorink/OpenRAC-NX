// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Deadlocked's built-in keyboard and mouse (game/rac4/keyboard_mouse) loaded as the port loads it,
// against a host table of the test's own, as Up Your Arsenal's test: the on-screen pad's context
// decides what the keys press; the mouse turns the follow and free-look cameras and a vehicle's gun
// itself; the number keys take a gun of the Quick Select.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "game/common/frontend/mouse_turn.h"
#include "game/common/keyboard_mouse/core.hpp"
#include "game/common/keyboard_mouse/kbm.hpp"
#include "game/common/mods.h"
#include "game/rac4-ntsc/host/menu_font.h"
#include "game/rac4-ntsc/host/mouse_cameras.h"
#include "game/rac4/keyboard_mouse/keyboard_mouse.h"
#include "game/rac4/keyboard_mouse/places.hpp"
#include "game/rac4/keyboard_mouse/words.h"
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

// What keyboard_mouse_in_use() answers: the keyboard and mouse were used last.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
bool g_keyboard_mouse_in_use = true;
// What typing() answers: whether a text entry of the game's is up.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
bool g_typing = false;

namespace openrac::mods {

// Takes an overlay's activity predicate; these checks draw no overlay.
void set_builtin_overlay_activity(openrac_mod*, bool (*)()) {}

}  // namespace openrac::mods

namespace openrac::frontend {
// Returns whether the checks set the keyboard and mouse as in use.
bool keyboard_mouse_in_use() {
    return g_keyboard_mouse_in_use;
}

// Returns whether the checks have a text entry up.
bool typing() {
    return g_typing;
}

// Takes the keys for the mods' button labels; the checks do not read them.
void set_prompt_keys(const std::string*, int) {}

// Takes the device the labels show; the checks do not read it.
void set_prompt_device(int) {}

// Takes the mouse-with-gamepad option; the checks do not read it.
void set_mouse_with_gamepad(bool) {}

// Takes the gyro options; the checks do not read them.
void set_gyro_options(const openrac::platform::GyroOptions&) {}

// Gives no gyro.
bool gyro_turn(float& yaw, float& pitch) {
    yaw = pitch = 0.0f;
    return false;
}

// Gives no turn waiting to be read.
void pending_gyro(float& yaw, float& pitch) {
    yaw = pitch = 0.0f;
}

// The mouse turn hook the mod set (frontend/mouse_turn.h).
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
MouseTurnFn g_mouse_turn = nullptr;

// Keeps the mouse turn hook the mod set.
void set_mouse_turn(MouseTurnFn fn) {
    g_mouse_turn = fn;
}
}  // namespace openrac::frontend

// The host C's side (mouse_cameras.h), as the game's build keeps it.
extern "C" {
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
// The test thread switches between the online menus and the game's own.
struct openrac_online_session openrac_online{};
openrac_rac4_follow_mouse_fn g_follow_mouse = nullptr;  // the follow camera's hook
openrac_rac4_free_look_fn g_free_look = nullptr;        // the free-look camera's hook
openrac_rac4_gun_mouse_fn g_gun_mouse = nullptr;        // a vehicle's gun's hook
bool g_online = false;                                  // a campaign online is on
bool g_online_turns = false;                            // a camera there takes the mouse
std::array<float, 3> g_online_look{};                   // the last turn that went out
bool g_gun = false;                                     // whether the seat has a gun
std::int32_t g_in_hand = 2;                             // the item in the hero's hand
std::vector<std::int32_t> g_equipped;                   // the items asked for

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

// Keeps the follow camera's hook the mod set.
void openrac_rac4_set_follow_mouse(openrac_rac4_follow_mouse_fn fn) {
    g_follow_mouse = fn;
}

// Keeps the free-look camera's hook the mod set.
void openrac_rac4_set_free_look(openrac_rac4_free_look_fn fn) {
    g_free_look = fn;
}

// Keeps the gun's hook the mod set.
void openrac_rac4_set_gun_mouse(openrac_rac4_gun_mouse_fn fn) {
    g_gun_mouse = fn;
}

// The menus' picture (menu_font.h): the rows' texts, the hints' icons and the selection frame.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
std::vector<openrac_menu_text> g_menu_texts;
std::vector<openrac_menu_icon> g_menu_icons;
std::vector<openrac_menu_box> g_menu_boxes;  // the pictures drawn
openrac_rac4_menu_slider g_menu_slider{};    // the slider filled last
std::array<float, 4> g_menu_bar{};
std::array<std::string, RAC4_ICONS> g_keys;  // the keys shown for the button icons

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

int openrac_take_menu_texts(openrac_menu_text* out) {
    std::copy(g_menu_texts.begin(), g_menu_texts.end(), out);
    return static_cast<int>(g_menu_texts.size());
}

int openrac_take_menu_icons(openrac_menu_icon* out) {
    std::copy(g_menu_icons.begin(), g_menu_icons.end(), out);
    return static_cast<int>(g_menu_icons.size());
}

int openrac_take_menu_boxes(openrac_menu_box* out) {
    std::copy(g_menu_boxes.begin(), g_menu_boxes.end(), out);
    return static_cast<int>(g_menu_boxes.size());
}

int openrac_rac4_menu_sliders(openrac_rac4_menu_slider out[OPENRAC_RAC4_SLIDERS_MAX]) {
    out[0] = g_menu_slider;
    return g_menu_slider.x1 > 0.0f ? 1 : 0;
}

void openrac_menu_tab_icons(int) {}

void openrac_rac4_menu_screen(float* width, float* height) {
    *width = 512.0f;
    *height = 416.0f;
}

int openrac_rac4_menu_bar(float bar[4]) {
    std::copy(g_menu_bar.begin(), g_menu_bar.end(), bar);
    return g_menu_bar[2] > 0.0f ? 1 : 0;
}

void openrac_rac4_key_icons(const char* const labels[RAC4_ICONS]) {
    std::copy(labels, labels + RAC4_ICONS, g_keys.begin());
}

// Answers g_gun.
int openrac_rac4_gun_turned(void) {
    return g_gun ? 1 : 0;
}

// Gives a Quick Select whose third slot is empty.
int openrac_rac4_quick_select(std::int32_t items[8], std::int32_t* held) {
    constexpr std::array<std::int32_t, 8> kItems = {2, 3, 0, 7, 6, 5, 8, 15};

    std::memcpy(items, kItems.data(), sizeof kItems);
    *held = g_in_hand;
    return 1;
}

// Records the item asked for and returns 1 for asked.
int openrac_rac4_equip(std::int32_t item) {
    g_equipped.push_back(item);
    return 1;
}

// A campaign online (coop.h, coop_mouse.h): whether one is on, whether a camera of the player's
// takes the mouse, and the last turn that went out.
int rac4_coop_on() {
    return g_online ? 1 : 0;
}

int rac4_coop_mouse_turns() {
    return g_online_turns ? 1 : 0;
}

void rac4_coop_mouse_look(float left, float down, int levels) {
    g_online_look = {left, down, static_cast<float>(levels)};
}
}

// Where the game is, as touch.c would say.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
const char* g_context = "foot";
// The context's hint, null for none.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
const char* g_hint = nullptr;

// The game's touch hook: it answers `g_context`, or fails when there is none.
extern "C" int (*openrac_game_touch)(const char**, const char* [OPENRAC_TOUCH_HINTS_MAX]) =
    [](const char** context, const char* hints[OPENRAC_TOUCH_HINTS_MAX]) {
        *context = g_context;
        hints[0] = g_hint;
        return g_context != nullptr ? 0 : -1;
    };

namespace {

// The guest memory the mod sees: 2 MiB, enough for the addresses the checks write.
constexpr std::uint32_t kMemorySize = 0x00200000u;
// A follow camera, its data and the stick values the game reads into.
constexpr std::uint32_t kCamera = 0x00150000u;
constexpr std::uint32_t kData = 0x00151000u;
constexpr std::uint32_t kTurn = 0x00152000u;
constexpr std::uint32_t kTilt = 0x00152004u;
// A free-look camera's state.
constexpr std::uint32_t kFps = 0x00153000u;

// The host's state as the mod sees it, set and read by the checks.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
std::vector<std::uint8_t> g_memory(kMemorySize);
std::string g_version = "ntsc";  // the game version
std::string g_game = "rac4";     // the game
openrac_input g_input{};         // this frame's keys and mouse
openrac_pad_fn g_pad = nullptr;  // the mod's pad callback
void* g_pad_user = nullptr;      // the pad callback's user pointer
int g_capture = -1;              // the mouse capture asked last, -1 for none
std::uint32_t g_taken = 0;       // the devices the mod took

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

// Prints a message of the mod's.
void host_log(openrac_mod*, int level, const char* text) {
    std::printf("[%d] keyboard-mouse: %s\n", level, text);
}

// Prints the reason the mod gave for failing to load.
void host_fail(openrac_mod*, const char* reason) {
    std::printf("failed: %s\n", reason);
}

// Returns the yes or no settings: the cursor captured, the menus' mouse and the key icons on, the rest off.
int setting_bool(openrac_mod*, const char* key) {
    return std::strcmp(key, "capture_cursor") == 0 || std::strcmp(key, "menu_mouse") == 0
                   || std::strcmp(key, "key_prompts") == 0
               ? 1
               : 0;
}

// Returns 0 for every whole-number setting.
std::int64_t setting_int(openrac_mod*, const char*) {
    return 0;
}

// Returns both mouse sensitivities at 1, walking at half the stick, and 0 for the rest.
double setting_float(openrac_mod*, const char* key) {
    // Both mouse sensitivities at 1, so a turn is the mouse's motion.
    if (std::strcmp(key, "mouse_sensitivity") == 0
        || std::strcmp(key, "mouse_sensitivity_y") == 0) {
        return 1.0;
    }

    return std::strcmp(key, "walk_speed") == 0 ? 0.5 : 0.0;
}

// Returns every bind's default key, the gyro off and the camera tilt held.
const char* setting_string(openrac_mod*, const char* key) {
    // Every bind is its default key.
    for (const kbm::ActionInfo& a : kbm::kActions) {
        // The action named by `key` gives its default.
        if (std::strcmp(a.key, key) == 0) {
            return a.fallback;
        }
    }

    // The gyro is off.
    if (std::strcmp(key, "gyro") == 0) {
        return "off";
    }

    return std::strcmp(key, "camera_tilt") == 0 ? "hold" : "";
}

// Keeps the mod's pad callback.
int host_on_pad(openrac_mod*, openrac_pad_fn fn, void* user) {
    g_pad = fn;
    g_pad_user = user;
    return 0;
}

// Takes the settings callback; the checks never call it.
int host_on_settings(openrac_mod*, openrac_frame_fn, void*) {
    return OPENRAC_HOOK_OK;
}

// Returns the address unchanged: the test's memory has no relocation.
openrac_gaddr host_relocate(openrac_gaddr a) {
    return a;
}

// Returns this frame's keys and mouse.
const openrac_input* host_input() {
    return &g_input;
}

// Records the devices the mod took.
int host_take_input(openrac_mod*, std::uint32_t devices) {
    g_taken |= devices;
    return 0;
}

// Records the mouse capture the mod asked for.
void host_capture_mouse(openrac_mod*, int capture) {
    g_capture = capture;
}

// Answers that the play status is unknown.
int host_play_status(openrac_play_status*) {
    return OPENRAC_HOOK_UNKNOWN;
}

// Returns the host table the mod loads with: the test's game, memory and callbacks.
openrac_api make_api() {
    openrac_api api{};

    api.size = sizeof api;
    api.api_major = OPENRAC_MOD_API_MAJOR;
    api.api_minor = OPENRAC_MOD_API_MINOR;
    api.game = g_game.c_str();
    api.version = g_version.c_str();
    api.openrac_version = "0.0.0";
    api.platform = "test";
    api.memory = g_memory.data();
    api.log = host_log;
    api.fail = host_fail;
    api.setting_bool = setting_bool;
    api.setting_int = setting_int;
    api.setting_float = setting_float;
    api.setting_string = setting_string;
    api.on_pad = host_on_pad;
    api.relocate_data = host_relocate;
    api.input = host_input;
    api.take_input = host_take_input;
    api.capture_mouse = host_capture_mouse;
    api.on_settings = host_on_settings;
    api.play_status = host_play_status;

    return api;
}

// Starts a new frame with no key held, focused and the mouse captured.
void tick() {
    const std::uint32_t t = g_input.tick + 1;

    g_input = openrac_input{};
    g_input.size = sizeof g_input;
    g_input.tick = t;
    g_input.focused = 1;
    g_input.captured = 1;
}

// The pad report the mod writes: the buttons (pressed is 0) and the sticks.
struct Report {
    std::uint8_t bytes[18];  // The report's bytes, as the game reads them.

    // Returns whether `button` is pressed.
    [[nodiscard]] bool held(std::uint16_t button) const {
        return ((bytes[0] | (bytes[1] << 8)) & button) == 0;
    }
};

// Returns the report the mod writes over an idle pad (no button, sticks centred).
Report read_pad() {
    Report r{};

    r.bytes[0] = r.bytes[1] = 0xFF;
    r.bytes[2] = r.bytes[3] = r.bytes[4] = r.bytes[5] = 0x80;
    g_pad(g_pad_user, 0, r.bytes, 18);

    return r;
}

// USB HID key codes of the keys the checks press.
constexpr int kKeyC = 6;
constexpr int kKeyF = 9;
constexpr int kControlLeft = 224;
constexpr int kKeyW = 26;
constexpr int kKeySpace = 44;
constexpr int kKeyEnter = 40;
constexpr int kKeyArrowRight = 79;
constexpr int kKeyArrowUp = 82;
constexpr int kDigit2 = 31;
constexpr int kDigit3 = 32;

// The table lives on: the mod keeps it.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): stubs get no context.
openrac_api g_api{};

// Loads the mod with the test's host table; returns what load returned.
int load() {
    g_api = make_api();
    return openrac::keyboard_mouse::load(&g_api, reinterpret_cast<openrac_mod*>(1));
}

// Returns the float at guest address `a`.
float mem_float(std::uint32_t a) {
    float f = 0.0f;

    std::memcpy(&f, g_memory.data() + a, 4);
    return f;
}

// Writes `f` at guest address `a`.
void set_float(std::uint32_t a, float f) {
    std::memcpy(g_memory.data() + a, &f, 4);
}

// Writes the 32-bit `v` at guest address `a`.
void set_word(std::uint32_t a, std::uint32_t v) {
    std::memcpy(g_memory.data() + a, &v, 4);
}

// Checks which keys and buttons each of the game's places stands for.
void contexts() {
    for (const char* play :
         {"foot", "foot_strafe", "swim", "grind", "default", "vehicle", "hoverbike", "gunner"}) {
        CHECK(kbm4::context_of(play) == kbm::Context::Play);
    }

    CHECK(kbm4::context_of("menu") == kbm::Context::Menu);
    CHECK(kbm4::context_of("front_end") == kbm::Context::Menu);
    CHECK(kbm4::context_of("dialog") == kbm::Context::Dialog);
    CHECK(kbm4::context_of("cutscene") == kbm::Context::Cutscene);
    CHECK(kbm4::context_of(nullptr) == kbm::Context::Cutscene);
}

// Loads only on Deadlocked, and hooks the cameras and the gun.
void loading() {
    g_game = "rac3";
    CHECK(load() != 0);
    g_game = "rac4";
    CHECK(load() == 0);
    CHECK(g_taken == (OPENRAC_INPUT_KEYBOARD | OPENRAC_INPUT_MOUSE));
    CHECK(g_follow_mouse != nullptr && g_free_look != nullptr && g_gun_mouse != nullptr);
    CHECK(openrac::frontend::g_mouse_turn != nullptr);
}

// Checks that each key offered by the manifest has one label and help text for Deadlocked.
void test_controls_text() {
    // Dodge and Last weapon belong to Going Commando alone.
    for (const auto& action : kbm::kActions) {
        const std::string_view key = action.key;
        const bool offered = key != "dodge" && key != "weapon_last";

        CHECK(
            std::ranges::count(kbm4::kControls, key, &openrac::mods::SettingText::key) == offered
        );
    }

    // Empty help would leave the player guessing which buttons change with the camera.
    for (const auto& row : kbm4::kControls) {
        CHECK(!row.name.empty() && !row.description.empty());
    }
}

// Checks the shoulder buttons behind the Controls tab's descriptions in each camera mode.
void test_shoulder_keys() {
    using kbm::Action;
    const kbm::ActionSet aim = kbm::bit(Action::FirstPerson);
    const kbm::ActionSet strafe = kbm::bit(Action::Strafe);

    CHECK(kbm::play_buttons(aim, true) == kbm::kL1);
    CHECK(kbm::play_buttons(strafe, true) == kbm::kL2);
    CHECK(kbm::foot_strafe_buttons(aim) == kbm::kL2);
    CHECK(kbm::foot_strafe_buttons(kbm::bit(Action::Aim)) == kbm::kL2);
    CHECK(kbm::foot_strafe_buttons(strafe) == 0);
    CHECK(kbm::foot_strafe_buttons(kbm::bit(Action::R2)) == kbm::kR2);
    CHECK(kbm4::vehicle_buttons(aim) == kbm::kL1);
    CHECK(kbm4::vehicle_buttons(strafe) == 0);
}

// Checks that C opens Quick Select in lock-strafe, crouches in third person and climbs in the
// Hovership. Enter confirms in a menu and the cursor is free.
void keys() {
    g_context = "foot";
    tick();
    g_input.keys[kKeyW] = g_input.keys[kKeySpace] = OPENRAC_KEY_HELD;
    g_input.keys[kKeyC] = OPENRAC_KEY_HELD;
    Report r = read_pad();

    CHECK(r.bytes[5] < 0x40 && r.held(kbm::kCross));
    CHECK(r.held(kbm::kR1) && !r.held(kbm::kR2) && g_capture == 1);
    g_context = "foot_strafe";
    tick();
    g_input.keys[kKeyC] = OPENRAC_KEY_HELD;
    r = read_pad();
    CHECK(r.held(kbm::kR2) && !r.held(kbm::kR1));
    g_context = "vehicle";
    tick();
    g_input.keys[kKeyC] = OPENRAC_KEY_HELD;
    r = read_pad();
    CHECK(r.held(kbm::kSquare) && !r.held(kbm::kR1));
    g_context = "menu";
    tick();
    read_pad();
    tick();
    g_input.keys[kKeyEnter] = OPENRAC_KEY_HELD | OPENRAC_KEY_PRESSED;
    r = read_pad();
    CHECK(r.held(kbm::kCross) && g_capture == 0);
}

// Checks that the online menus receive no second press from the mod for an arrow or a click.
void test_online_menu_keys() {
    g_context = "menu";

    // The game's own menus still use the mod's buttons on either side of online play.
    for (const int online : {0, 1, 0}) {
        openrac_online.front_input = online;
        tick();
        g_input.keys[kKeyArrowUp] = OPENRAC_KEY_HELD | OPENRAC_KEY_PRESSED;
        g_input.pointer_inside = 1;
        g_input.mouse_pressed = OPENRAC_MOUSE_LEFT;
        const Report pad = read_pad();

        CHECK(pad.held(kbm::kUp) == !online);
        CHECK(pad.held(kbm::kCross) == !online);
        tick();
        read_pad();
    }
}

// The arrows are the d-pad in play, the bots' orders, and move nobody; not while the port's menu is
// up.
void bot_orders() {
    g_context = "foot_strafe";
    CHECK(load() == 0);
    tick();
    g_input.keys[kKeyArrowUp] = g_input.keys[kKeyArrowRight] = OPENRAC_KEY_HELD;
    Report r = read_pad();

    CHECK(r.held(kbm::kUp) && r.held(kbm::kRight) && !r.held(kbm::kDown) && !r.held(kbm::kLeft));
    CHECK(r.bytes[4] >= 0x7F && r.bytes[4] <= 0x80 && r.bytes[5] >= 0x7F && r.bytes[5] <= 0x80);
    tick();
    g_input.keys[kKeyArrowUp] = OPENRAC_KEY_HELD;
    g_input.overlay = 1;
    r = read_pad();
    CHECK(!r.held(kbm::kUp));
    g_input.overlay = 0;
}

// The number keys take their slot's gun, an empty slot nothing; none in a vehicle.
void weapons() {
    g_context = "foot";
    CHECK(load() == 0);
    tick();
    read_pad();
    tick();
    g_input.keys[kDigit2] = OPENRAC_KEY_HELD | OPENRAC_KEY_PRESSED;
    read_pad();
    CHECK(!g_equipped.empty() && g_equipped.back() == 3);
    g_in_hand = 3;
    g_equipped.clear();
    tick();
    g_input.keys[kDigit3] = OPENRAC_KEY_HELD | OPENRAC_KEY_PRESSED;
    read_pad();
    CHECK(g_equipped.empty());
    g_context = "vehicle";
    tick();
    g_input.keys[kDigit2] = OPENRAC_KEY_HELD | OPENRAC_KEY_PRESSED;
    read_pad();
    CHECK(g_equipped.empty());
}

// The follow camera's two arms turn at once by the mouse.
void follow_camera() {
    constexpr float kUp[3] = {0.0f, 0.0f, 1.0f};

    g_context = "foot";
    CHECK(load() == 0);
    set_word(kCamera + 0x70u, kData);
    set_word(kData + 0x1F0u, 0);
    set_float(kData + 0x180u, -5.0f);
    set_float(kData + 0x190u, -5.0f);

    // A tick for the mod to see the camera, then one with the mouse moved.
    for (const float dx : {0.0f, 100.0f}) {
        tick();
        g_input.mouse_dx = dx;
        read_pad();
        g_follow_mouse(kCamera, kTurn, kTilt, kUp);
    }

    const float yaw = -100.0f * kbm::kRadiansPerPixel;

    CHECK(std::abs(mem_float(kData + 0x184u) - (-5.0f * std::sin(yaw))) < 1e-4f);
    CHECK(std::abs(mem_float(kData + 0x194u) - (-5.0f * std::sin(yaw))) < 1e-4f);
}

// Lock-strafe's camera turns by its angles.
void free_look() {
    g_context = "foot_strafe";
    CHECK(load() == 0);
    set_float(kFps + 0xB4u, 0.8f);
    set_float(kFps + 0xB8u, -0.8f);

    // A tick for the mod to see the camera, then one with the mouse moved.
    for (const float d : {0.0f, 100.0f}) {
        tick();
        g_input.mouse_dx = d;
        g_input.mouse_dy = d;
        read_pad();
        g_free_look(kFps);
    }

    CHECK(std::abs(mem_float(kFps + 0x40u) + 100.0f * kbm::kRadiansPerPixel) < 1e-4f);
    CHECK(mem_float(kFps + 0x60u) > 0.0f);
}

// In a vehicle with a gun the mouse turns the gun, once, and the stick rests; without one the mouse
// is the right stick.
void vehicle_gun() {
    float left = 0.0f;
    float down = 0.0f;

    g_context = "gunner";
    g_gun = true;
    CHECK(load() == 0);
    tick();
    read_pad();
    tick();
    g_input.mouse_dx = 100.0f;
    g_input.mouse_dy = 50.0f;
    const Report still = read_pad();

    CHECK(still.bytes[2] >= 0x7F && still.bytes[2] <= 0x80);
    CHECK(g_gun_mouse(&left, &down) == 1);
    CHECK(std::abs(left + 100.0f * kbm::kRadiansPerPixel) < 1e-4f && down > 0.0f);
    CHECK(g_gun_mouse(&left, &down) == 0);
    g_gun = false;
    g_context = "hoverbike";
    tick();
    g_input.mouse_dx = 100.0f;
    CHECK(read_pad().bytes[2] > 0x90);
    CHECK(g_gun_mouse(&left, &down) == 0);
}

}  // namespace

// Checks a list with as many rows as the title, 30 pixels apart from y 100, and a button hint.
void menu_list() {
    // Quit follows the five game rows (seen in game code: title_menu_open).
    constexpr int kRows = 6;
    int selected = 0;
    int confirmed = -1;
    std::uint16_t before = 0;

    g_context = "menu";
    CHECK(load() == 0);
    g_menu_icons = {{0x12, 391.0f, 390.0f, 463.0f, 405.0f}};

    const auto step = [&](float x, float y, bool down, bool now) {
        const float at = 100.0f + 30.0f * static_cast<float>(selected);

        g_menu_bar = {46.0f, at - 10.0f, 464.0f, at + 10.0f};
        g_menu_texts = {{391.0f, 390.0f, 463.0f, 405.0f, 1}};

        // Give each title row a text the mouse can find.
        for (int i = 0; i < kRows; ++i) {
            const float row = 100.0f + 30.0f * static_cast<float>(i);

            g_menu_texts.push_back({200.0f, row - 7.0f, 312.0f, row + 7.0f, 0});
        }

        tick();
        g_input.captured = 0;
        g_input.pointer_inside = 1;
        g_input.pointer_x = x / 512.0f;
        g_input.pointer_y = y / 416.0f;
        g_input.mouse_held = down ? OPENRAC_MOUSE_LEFT : 0;
        g_input.mouse_pressed = now ? OPENRAC_MOUSE_LEFT : 0;
        const Report r = read_pad();
        const auto held = static_cast<std::uint16_t>(
            (r.held(kbm::kUp) ? kbm::kUp : 0) | (r.held(kbm::kDown) ? kbm::kDown : 0)
            | (r.held(kbm::kCross) ? kbm::kCross : 0)
        );
        const auto went = static_cast<std::uint16_t>(held & ~before);

        before = held;
        selected += (went & kbm::kDown) != 0 ? 1 : (went & kbm::kUp) != 0 ? -1 : 0;
        confirmed = (went & kbm::kCross) != 0 ? selected : confirmed;

        return r;
    };
    const auto rest = [&](float x, float y) {
        for (int i = 0; i < 60; ++i) {
            step(x, y, false, false);
        }
    };

    rest(256.0f, 160.0f);
    CHECK(selected == 2 && confirmed == -1);
    step(256.0f, 100.0f, true, true);
    rest(256.0f, 100.0f);
    CHECK(selected == 0 && confirmed == 0);
    CHECK(step(430.0f, 397.0f, true, true).held(kbm::kTriangle));
    rest(430.0f, 397.0f);
    CHECK(selected == 0);

    // A click on Quit must travel all the way from the first row before pressing Cross.
    constexpr float kLast = 100.0f + 30.0f * (kRows - 1);
    step(256.0f, kLast, true, true);
    rest(256.0f, kLast);
    CHECK(selected == kRows - 1 && confirmed == selected);
    g_menu_bar = {};
    g_menu_texts.clear();
    g_menu_icons.clear();
}

// One tick of a menu with the pointer at (`x`, `y`) of the game's screen and the left button `down`
// (`now`: this tick).
Report menu_tick(float x, float y, bool down, bool now) {
    tick();
    g_input.captured = 0;
    g_input.pointer_inside = 1;
    g_input.pointer_x = x / 512.0f;
    g_input.pointer_y = y / 416.0f;
    g_input.mouse_held = down ? OPENRAC_MOUSE_LEFT : 0;
    g_input.mouse_pressed = now ? OPENRAC_MOUSE_LEFT : 0;

    return read_pad();
}

// Checks that clicking Yes moves the frame off No before the mouse confirms the choice.
void test_question_buttons() {
    g_context = "menu";
    CHECK(load() == 0);

    // Two neighbouring buttons of 100 by 20 pixels, with No on the left.
    g_menu_boxes = {{150.0f, 220.0f, 250.0f, 240.0f}, {260.0f, 220.0f, 360.0f, 240.0f}};
    g_menu_bar = {150.0f, 220.0f, 250.0f, 240.0f};
    bool yes = false;
    bool confirmed = false;

    // Allow a full second at 60 Hz for the two pad presses.
    for (int tick_number = 0; tick_number < 60; ++tick_number) {
        const Report pad = menu_tick(310.0f, 230.0f, tick_number == 0, tick_number == 0);

        // Cross on the initial frame would dismiss the question.
        CHECK(yes || !pad.held(kbm::kCross));
        confirmed = confirmed || pad.held(kbm::kCross);

        // The game moves its frame onto Yes after Right.
        if (pad.held(kbm::kRight)) {
            yes = true;
            g_menu_bar = {260.0f, 220.0f, 360.0f, 240.0f};
        }
    }

    CHECK(confirmed);
    g_menu_boxes.clear();
    g_menu_bar = {};
}

// The mouse on a page of pictures, three rows of four: the frame goes to the picture clicked, row
// first, and Cross is pressed there once.
void menu_pictures() {
    int row = 0;
    int column = 0;
    int confirmed = -1;
    std::uint16_t before = 0;

    g_context = "menu";
    CHECK(load() == 0);

    const auto step = [&](float x, float y, bool down, bool now) {
        const auto left = [](int c) {
            return 100.0f + 60.0f * static_cast<float>(c);
        };
        const auto top = [](int r) {
            return 100.0f + 60.0f * static_cast<float>(r);
        };

        g_menu_boxes.clear();

        // Each picture, a little smaller than the frame.
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 4; ++c) {
                g_menu_boxes.push_back({left(c), top(r), left(c) + 40.0f, top(r) + 40.0f});
            }
        }

        g_menu_bar = {left(column) - 5, top(row) - 5, left(column) + 45, top(row) + 45};
        const Report r = menu_tick(x, y, down, now);
        std::uint16_t held = 0;

        for (const std::uint16_t b : {kbm::kUp, kbm::kDown, kbm::kLeft, kbm::kRight, kbm::kCross}) {
            held = static_cast<std::uint16_t>(held | (r.held(b) ? b : 0));
        }

        const auto went = static_cast<std::uint16_t>(held & ~before);

        before = held;
        row += (went & kbm::kDown) != 0 ? 1 : (went & kbm::kUp) != 0 ? -1 : 0;
        column += (went & kbm::kRight) != 0 ? 1 : (went & kbm::kLeft) != 0 ? -1 : 0;
        confirmed = (went & kbm::kCross) != 0 ? 4 * row + column : confirmed;
    };
    const auto rest = [&](float x, float y) {
        for (int i = 0; i < 90; ++i) {
            step(x, y, false, false);
        }
    };

    // The pointer over the third of the second row, then a click on the first of the third.
    rest(240.0f, 180.0f);
    CHECK(row == 1 && column == 2 && confirmed == -1);
    step(120.0f, 240.0f, true, true);
    rest(120.0f, 240.0f);
    CHECK(row == 2 && column == 0 && confirmed == 8);
    // Between the pictures nothing is chosen.
    rest(150.0f, 210.0f);
    CHECK(row == 2 && column == 0 && confirmed == 8);
    g_menu_boxes.clear();
    g_menu_bar = {};
}

// The mouse on a slider of the selected row, which goes by tenths: right held until it is within
// half a step of the pointer, and no way back.
void menu_slider() {
    float value = 0.2f;
    std::uint16_t before = 0;

    g_context = "menu";
    CHECK(load() == 0);
    g_menu_bar = {46.0f, 90.0f, 464.0f, 110.0f};
    g_menu_texts = {{60.0f, 93.0f, 150.0f, 107.0f, 0}};
    g_menu_boxes = {{300.0f, 95.0f, 400.0f, 105.0f}};

    for (int i = 0; i < 60; ++i) {
        g_menu_slider = {300.0f, 95.0f, 400.0f, 105.0f, value};
        const Report r = menu_tick(372.0f, 100.0f, true, i == 0);
        const bool right = r.held(kbm::kRight);

        CHECK(!r.held(kbm::kCross) && !r.held(kbm::kLeft));
        value += right && before == 0 ? 0.1f : 0.0f;
        // The game repeats a button held.
        before = right && i % 4 != 0 ? kbm::kRight : 0;
    }

    CHECK(value > 0.65f && value < 0.75f);

    // Off the screen it takes no click: Cross again.
    g_menu_boxes.clear();
    menu_tick(372.0f, 100.0f, false, false);
    menu_tick(372.0f, 100.0f, false, false);
    CHECK(menu_tick(372.0f, 100.0f, true, true).held(kbm::kCross));
    g_menu_slider = {};
    g_menu_texts.clear();
    g_menu_bar = {};
}

// Checks the keys for the current context and the switch back to pad icons.
void key_icons() {
    g_context = "foot_strafe";
    CHECK(load() == 0);
    tick();
    read_pad();
    CHECK(g_keys[0x14 - RAC4_FIRST_ICON] == "SPACE" && g_keys[0x15 - RAC4_FIRST_ICON] == "LMB");
    CHECK(g_keys[0x18 - RAC4_FIRST_ICON] == "WASD" && g_keys[0x19 - RAC4_FIRST_ICON] == "MOUSE");
    // The d-pad: in play the keys that give the bots their orders (bot_orders()), in a menu its own.
    CHECK(g_keys[0x1A - RAC4_FIRST_ICON] == "LEFT" && g_keys[0x1B - RAC4_FIRST_ICON] == "RIGHT");
    CHECK(g_keys[0x1C - RAC4_FIRST_ICON] == "DOWN" && g_keys[0x1D - RAC4_FIRST_ICON] == "UP");

    // The on-foot page button is Square with lock-strafe (seen in game code: func_004A9568).
    tick();
    g_input.mouse_held = OPENRAC_MOUSE_RIGHT;
    g_input.keys[kKeyF] = OPENRAC_KEY_HELD;
    const auto strafe = read_pad();

    CHECK(strafe.held(kbm::kTriangle) && strafe.held(kbm::kSquare));
    CHECK(g_keys[0x13 - RAC4_FIRST_ICON] == "F");

    // The other camera uses R1 for the same job.
    g_context = "foot";
    tick();
    g_input.mouse_held = OPENRAC_MOUSE_RIGHT;
    g_input.keys[kControlLeft] = OPENRAC_KEY_HELD;
    const auto foot = read_pad();

    CHECK(foot.held(kbm::kTriangle) && foot.held(kbm::kR1));
    CHECK(g_keys[0x15 - RAC4_FIRST_ICON] == "CTRL");
    g_keyboard_mouse_in_use = false;
    tick();
    read_pad();
    CHECK(g_keys[0x13 - RAC4_FIRST_ICON].empty());
    CHECK(g_keys[0].empty() && g_keys[0x18 - RAC4_FIRST_ICON].empty());
    CHECK(g_keys[0x1D - RAC4_FIRST_ICON].empty());
    g_keyboard_mouse_in_use = true;
}

int main() {
    test_controls_text();
    test_shoulder_keys();
    contexts();
    loading();
    keys();
    test_online_menu_keys();
    bot_orders();
    weapons();
    follow_camera();
    free_look();
    vehicle_gun();
    menu_list();
    test_question_buttons();
    menu_pictures();
    menu_slider();
    key_icons();
    std::puts("keyboard-mouse rac4: all passed");

    return 0;
}
