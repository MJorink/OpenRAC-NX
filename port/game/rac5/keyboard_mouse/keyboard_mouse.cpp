// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Keyboard and mouse for Size Matters, built into the port (keyboard_mouse.h), as Up Your
// Arsenal's (game/rac3/keyboard_mouse/keyboard_mouse.cpp). What every game does alike is
// game/common/keyboard_mouse's. The mouse turns the game's two cameras by its own angles
// (rac5-ntsc/host/look.h), the number keys and the wheel take the Quick Select's items, the
// pointer selects the rows of the menus' lists, and the buttons in the game's texts are drawn as
// the player's keys. The rest is the pad's report. It writes no other game state.
//
// The game reads its pad thirty times a second and the port its devices sixty: what the devices
// did in the blanks between two reads is put together here, or half the keys tapped and half the
// mouse's motion would be lost.

#include "keyboard_mouse.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <string>

#include "game/common/key_labels.h"
#include "game/common/keyboard_mouse/core.hpp"
#include "game/common/keyboard_mouse/direct.hpp"
#include "game/rac5-ntsc/host/game_state.h"
#include "game/rac5-ntsc/host/key_caps.h"
#include "game/rac5-ntsc/host/look.h"
#include "game/rac5-ntsc/host/menu_mouse.h"
#include "openrac/game_host.h"
#include "openrac/mod.hpp"
#include "places.hpp"

namespace {

using kbm::Action;
using kbm::Context;

// Returns the settings, whose times are turned into the game's frames.
kbm::Settings settings_of(openrac::Mod& mod) {
    return kbm::read_settings(mod, static_cast<float>(rac5_steps_a_second()));
}

// A tick's input and where the game is, with the on-screen pad's context.
struct Tick : kbm::TickInput {
    const char* touch = nullptr;  // the on-screen pad's context name, null for none
};

// What the devices did since the game's last read of its pad.
struct Since {
    openrac_input in{};  // the devices now, with every press and the whole motion since then
    kbm::GyroLook gyro;  // the gyro's motion since then
    bool waits = false;  // the game has not read them yet
};

// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): no state pointer (11.4)
// The mod's handle, set at load.
openrac::Mod* g_mod = nullptr;
// The settings, read at load and again when they change.
kbm::Settings g_set;
// What the keys and the mouse hold now, and the weapon keys.
kbm::PlayState g_play;
kbm::WeaponKeys g_weapons;
// The devices since the last read, and the reads counted: the clock of the cameras and the keys.
Since g_since;
std::uint32_t g_reads = 0;
// The menus' pointer at the last read, in the game's 2D pixels, and whether the button of a click
// beside the rows is still down.
float g_pointer_x = -1.0f;
float g_pointer_y = -1.0f;
bool g_click_beside = false;
// The turn that the game's cameras have not taken yet, in radians to the left and down, and the
// read at which one of them asked last.
float g_left = 0.0f;
float g_down = 0.0f;
std::uint32_t g_asked = kbm::kNoTick;

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

// After each vertical blank: adds what the devices did in it to what the game has not read yet.
void gather() {
    const openrac_input* now = g_mod->api().input();

    // Without a window there are no devices.
    if (now == nullptr) {
        return;
    }

    const openrac_input before = g_since.in;
    openrac_input& in = g_since.in;

    in = *now;

    // The presses and the motion of the blanks before this one stay until the game reads them.
    if (g_since.waits) {
        // A key pressed in an earlier blank counts even when it is up again.
        for (std::size_t k = 0; k < std::size(in.keys); ++k) {
            in.keys[k] |= static_cast<std::uint8_t>(before.keys[k] & OPENRAC_KEY_PRESSED);
        }

        in.mouse_pressed |= before.mouse_pressed;
        in.mouse_dx += before.mouse_dx;
        in.mouse_dy += before.mouse_dy;
        in.wheel_x += before.wheel_x;
        in.wheel_y += before.wheel_y;
    }

    g_since.waits = true;

    const Tick t = kbm::touch_tick<Tick>(&in, kbm5::context_of);
    const kbm::GyroLook gyro = kbm::gyro_look(t, g_set, rac5_looks_around(0) != 0);

    g_since.gyro.on = gyro.on;
    g_since.gyro.dx += gyro.dx;
    g_since.gyro.dy += gyro.dy;
}

// The number keys, the wheel and Last weapon: the Quick Select item they name. Only on foot, and
// not while the Quick Select is open.
void weapons(const Tick& t) {
    std::array<std::int32_t, RAC5_QUICK_SELECT_SLOTS> slots{};
    std::int32_t held = 0;

    static_assert(RAC5_QUICK_SELECT_SLOTS == kbm::kQuickSelectSlots);

    // The Quick Select open, not on foot, or not in play.
    if (g_play.ring_open || !kbm::on_foot(t.touch) || rac5_quick_select(slots.data(), &held) == 0) {
        return;
    }

    const std::int32_t item = g_weapons.pick(g_set.binds, t, slots, held, g_reads);

    // An item to take that the game took up.
    if (item != 0 && rac5_equip(item) != 0) {
        g_weapons.asked_for(item, g_reads);
    }
}

// The mouse and the gyro on the cameras, with the `ring` closed and the pad's right stick not
// turning them (`pad_look`): the game's follow camera and the hero's own view take the motion
// themselves (look below); a camera of another kind gets it as the right stick, into `v`.
void cameras(const Tick& t, bool ring, bool pad_look, kbm::Virtual& v) {
    const bool looks = (t.play || g_since.gyro.on) && !ring && !pad_look;
    const float dx = (t.play ? t.in->mouse_dx : 0.0f) + g_since.gyro.dx;
    const float dy = (t.play ? t.in->mouse_dy : 0.0f) + g_since.gyro.dy;
    const bool turns = kbm::DirectCameras::running(g_asked, g_reads);

    // Nothing for a camera that did not ask, nor what a device's bad report is no number of.
    if (!looks || !turns || !std::isfinite(dx) || !std::isfinite(dy)) {
        g_left = g_down = 0.0f;
    } else {
        g_left += kbm::DirectLook::yaw(dx, dy, g_set.look);
        g_down += kbm::DirectLook::pitch(dx, dy, g_set.look);
    }

    // The stick, whose tilt starts again at rest after another camera.
    if (looks && !turns && std::isfinite(dx) && std::isfinite(dy)) {
        g_play.look.step(dx, dy, false, g_set.look);
        v.right_x = g_play.look.x;
        v.right_y = g_play.look.y;
    } else {
        g_play.look.reset();
    }
}

// Out of play the row or the picture under the pointer becomes the selected one (menu_mouse.h), and
// a click there is Cross. A click beside them is not: it is taken out of the actions `held` as long
// as its button is down.
void menus_mouse(const Tick& t, kbm::ActionSet& held) {
    const bool on = t.pointer && g_set.menu_mouse;
    const float x = t.in->pointer_x * RAC5_MENU_WIDTH - RAC5_MENU_LEFT;
    const float y = t.in->pointer_y * RAC5_MENU_HEIGHT - RAC5_MENU_TOP;
    const bool click = on && kbm::mouse_bind(g_set.binds, t, Action::MenuConfirm, true);
    const bool down = on && kbm::mouse_bind(g_set.binds, t, Action::MenuConfirm, false);
    // Half a pixel of the game's: a mouse that shakes on the table does not move.
    const bool moved = std::abs(x - g_pointer_x) >= 0.5f || std::abs(y - g_pointer_y) >= 0.5f;

    // The place it was seen at last stays until it has moved away from it.
    if (moved) {
        g_pointer_x = x;
        g_pointer_y = y;
    }

    rac5_menu_pointer(on ? 1 : 0, moved ? 1 : 0, click ? 1 : 0, x, y);
    g_click_beside =
        down && (g_click_beside || (click && rac5_menu_under_pointer() == RAC5_MENU_BESIDE));

    // The menu does not see this click.
    if (g_click_beside) {
        held &= ~kbm::bit(Action::MenuConfirm);
    }
}

// Takes the whole 65536ths of a turn out of `radians`, as look.h has them; the rest stays there.
std::int16_t take_parts(float& radians) {
    constexpr float kPart = 2.0f * std::numbers::pi_v<float> / 65536.0f;
    // A turn beyond a half in one frame is a jump of the pointer, not a look.
    const float parts = std::clamp(std::round(radians / kPart), -32'767.0f, 32'767.0f);

    radians = std::clamp(radians - parts * kPart, -kPart, kPart);

    return static_cast<std::int16_t>(parts);
}

// The game's cameras ask what the first player's mouse and gyro do to them (look.h).
void look(int /*player*/, rac5_look* out) {
    g_asked = g_reads;
    out->left = take_parts(g_left);
    out->down = take_parts(g_down);
}

// The buttons in the game's texts as the player's keys, while they are on the keyboard and mouse;
// the game's own on the gamepad.
void show_keys(const Tick& t) {
    namespace kp = openrac::key_prompts;
    // The font's four buttons are in the order of the shared list of icons.
    static_assert(kp::kCross == 0 && kp::kSquare == 1 && kp::kTriangle == 2 && kp::kCircle == 3);
    const kp::Labels labels = kbm::prompt_labels(g_set, kbm::prompt_actions(t.where, -1));
    std::array<std::string, RAC5_KEY_CAPS> words;
    std::array<const char*, RAC5_KEY_CAPS> shown{};

    // Each button's key, by its name on a key.
    for (std::size_t i = 0; i < words.size(); ++i) {
        words[i] = labels[i].empty() ? "" : openrac::keys::icon_label(labels[i]);
        shown[i] = words[i].c_str();
    }

    rac5_key_labels(shown.data());
}

// The game's read of its first pad, from the keyboard and mouse, over the gamepad's `pad`.
void step(kbm::PadState pad) {
    const Tick t = kbm::touch_tick<Tick>(&g_since.in, kbm5::context_of);
    bool changed = false;
    kbm::ActionSet held = g_play.begin(*g_mod, g_set, t, changed);
    const bool play = t.where == Context::Play;
    kbm::Virtual v;

    ++g_reads;
    menus_mouse(t, held);
    v.held = play ? kbm5::play_buttons(t.touch, held) : kbm::buttons_with_dialog(t.where, held);
    // One read of the pad long, which is a tap.
    v.held |= kbm::press_if(
        play && kbm::pressed_now(g_set.binds, t, Action::CameraReset), kbm5::camera_behind(t.touch)
    );
    g_play.menu_steps(g_set.binds, t, held, true, play, v);
    const bool ring = g_play.quick_select(t, held, g_set, v);

    weapons(t);
    cameras(t, ring, pad.look, v);
    g_play.pad = v;
    show_keys(t);
}

// Takes the host's pad read for `port`: fills the `size` bytes of `report` from the keys and mouse
// since the last read.
void on_pad(int port, std::uint8_t* report, int size) {
    g_play.read_pad(*g_mod, port, report, size, [](const openrac_input*, kbm::PadState pad) {
        step(pad);
        g_since.waits = false;
        g_since.gyro = {};
    });
}

// Loads the mod on Size Matters: resets the state and hooks the cameras and the pad. Throws on
// another game or an old port.
void load(openrac::Mod& mod) {
    // This build is for Size Matters alone.
    if (mod.game() != "rac5") {
        throw openrac::Error("this is Size Matters' keyboard and mouse");
    }

    // The keyboard and mouse need the port's input interface.
    if (!mod.has_input()) {
        throw openrac::Error("needs OpenRAC with mod interface 1.3 (the keyboard and mouse)");
    }

    g_mod = &mod;
    g_set = settings_of(mod);
    g_play.reset();
    g_weapons = {};
    g_since = {};
    g_reads = 0;
    g_left = g_down = 0.0f;
    g_asked = kbm::kNoTick;
    g_click_beside = false;
    mod.take_input(OPENRAC_INPUT_KEYBOARD | OPENRAC_INPUT_MOUSE);
    rac5_look_set_source(look);
    mod.on_frame(gather);
    kbm::hook_ticks(mod, [] { g_set = settings_of(*g_mod); }, on_pad);
}

}  // namespace

namespace openrac::keyboard_mouse {

void query(openrac_mod_info* info) {
    kbm::query(info);
}

int load(const openrac_api* api, openrac_mod* mod) {
    return kbm::load(api, mod, ::load);
}

}  // namespace openrac::keyboard_mouse
