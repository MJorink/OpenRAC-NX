// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Keyboard and mouse for Deadlocked, built into the port (keyboard_mouse.h), as Up Your Arsenal's
// (game/rac3/keyboard_mouse/keyboard_mouse.cpp). What every game does alike is
// game/common/keyboard_mouse's; the follow and free-look cameras are Up Your Arsenal's too
// (free_look.hpp), and so are the buttons on foot (strafe_buttons.hpp). What differs: a vehicle's
// gun is turned at the routine that aims it (rac4-ntsc/host/aim_mouse.c), and the number keys take
// the eight guns of the Quick Select's page through the game's own switch. It writes the pad
// report and, in play, those cameras' and guns' angles and the item asked for, never other game
// state. In menus the mouse points at the rows and the button icons the game drew (menu_mouse.hpp;
// the selected row is the game's own selection frame), and the button icons in texts are drawn as
// the player's keys (rac4-ntsc/host/key_caps.c).

#include "keyboard_mouse.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "frame_seek.hpp"
#include "game/common/key_labels.h"
#include "game/common/keyboard_mouse/core.hpp"
#include "game/common/keyboard_mouse/direct.hpp"
#include "game/common/keyboard_mouse/free_look.hpp"
#include "game/common/keyboard_mouse/menu_mouse.hpp"
#include "game/rac4-ntsc/host/coop.h"
#include "game/rac4-ntsc/host/coop_mouse.h"
#include "game/rac4-ntsc/host/menu_font.h"
#include "game/rac4-ntsc/host/mouse_cameras.h"
#include "openrac/game_host.h"
#include "openrac/mod.hpp"
#include "places.hpp"

namespace {

using kbm::Action;
using kbm::Context;

// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): the mod's free functions and the game's hooks carry no state pointer (11.4)
// The mod's handle, set at load.
openrac::Mod* g_mod = nullptr;
// The settings, read at load and again when they change.
kbm::Settings g_set;
// What the keys and the mouse hold now, the cameras the mouse turns and the weapon keys.
kbm::PlayState g_play;
kbm::DirectCameras g_cams;
kbm::WeaponKeys g_weapons;
// The mouse's motion a vehicle's gun has not taken yet, in radians to the left and down.
float g_gun_left = 0.0f;
float g_gun_down = 0.0f;
// The menus' lists under the mouse, the pointer's last place in the game's pixels, and whether the
// button of a click the mouse took is still down.
kbm::lists::ListMouse g_list;
// The item of a page of pictures the selection is on its way to.
kbm4::FrameSeek g_item;
float g_last_px = -1.0f;
float g_last_py = -1.0f;
bool g_click_held = false;
// The free-look camera's tilt limit, from the game's pitch limits at its last turn.
float g_look_limit = kbm::kFirstPersonTiltLimit;

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

// A tick's input and where the game is, with the on-screen pad's context.
struct Tick : kbm::TickInput {
    const char* touch = nullptr;  // The on-screen pad's context name, null for none.
    const char* hint = nullptr;   // Its first hint, null for none.
};

// The number keys, the wheel and Last weapon: the Quick Select item they name, asked for as the
// game's own switch does. Only on foot, and not while the Quick Select is open.
void weapons(const Tick& t) {
    std::array<std::int32_t, kbm::kQuickSelectSlots> slots{};
    std::int32_t held = 0;

    // The Quick Select open, not on foot, or no hero.
    if (g_play.ring_open || !kbm::on_foot(t.touch)
        || openrac_rac4_quick_select(slots.data(), &held) == 0) {
        return;
    }

    const std::int32_t item = g_weapons.pick(g_set.binds, t, slots, held, g_play.tick);

    // An item to take that the game took up.
    if (item != 0 && openrac_rac4_equip(item) != 0) {
        g_weapons.asked_for(item, g_play.tick);
    }
}

// The mouse and the gyro on the cameras, with the `ring` closed and the pad's right stick not
// turning them (`pad_look`): in play with the cursor captured the mouse turns the follow and
// free-look cameras and a vehicle's gun itself, and is the right stick into `v` where none of them
// runs; the pad's own stick (`pad_buttons` held for the gyro's aim) wins.
void cameras(const Tick& t, bool ring, bool pad_look, std::uint16_t pad_buttons, kbm::Virtual& v) {
    const bool vehicle = kbm4::in_vehicle(t.touch);
    kbm::DirectCameras::Motion m =
        g_cams.motion(t, g_set, ring, pad_look, v.held | pad_buttons, 1.0f, false, g_play.tick);

    // From a tilt held to a speed, or back: the stick starts again at rest.
    if (vehicle != g_cams.stick_speed) {
        g_play.look.reset();
    }

    g_cams.stick_speed = vehicle;

    // A campaign online: every computer turns this player's camera, by what goes out with his pad.
    if (rac4_coop_on() != 0) {
        const bool turns = rac4_coop_mouse_turns() != 0;

        // A camera or a gun takes the motion itself; the stick rests.
        if (turns && m.looks) {
            rac4_coop_mouse_look(
                kbm::DirectLook::yaw(m.dx, m.dy, g_set.look),
                kbm::DirectLook::pitch(m.dx, m.dy, g_set.look),
                g_set.look.pitch_holds ? 0 : 1
            );
        }

        g_gun_left = g_gun_down = 0.0f;
        g_cams.aims = g_cams.follows = false;
        g_cams.route(t, m.looks && !turns, m.dx, m.dy, g_play.look, g_set, v);
        return;
    }

    // A gun that the mouse turns takes the motion at its own update; the stick stays at rest.
    if (vehicle && openrac_rac4_gun_turned() != 0) {
        g_gun_left += m.looks ? kbm::DirectLook::yaw(m.dx, m.dy, g_set.look) : 0.0f;
        g_gun_down += m.looks ? kbm::DirectLook::pitch(m.dx, m.dy, g_set.look) : 0.0f;
        m.looks = false;
    } else {
        g_gun_left = g_gun_down = 0.0f;
    }

    g_cams.apply(t, m, pad_look, g_play.tick, g_play.look, g_set, v);
}

// A vehicle's gun, before it turns by the stick (mouse_cameras.h): the motion kept for it.
int gun_mouse(float* left, float* down) {
    *left = g_gun_left;
    *down = g_gun_down;
    g_gun_left = g_gun_down = 0.0f;

    return *left != 0.0f || *down != 0.0f ? 1 : 0;
}

// The turn the next tick makes for mouse motion it has not read yet (frontend/mouse_turn.h).
bool picture_turn(float dx, float dy, openrac::frontend::MouseTurn* out) {
    // No mod yet: the frames are the interpolated camera.
    return g_mod != nullptr
           && g_cams.frame_turn(
               dx,
               dy,
               g_set,
               false,
               kbm::kWorldUp,
               {},
               g_look_limit,
               kbm::follow_max_elevation(kbm::kFollowTiltRange),
               out
           );
}

// The sliders shown now: those the game filled whose track the menus drew since the last tick.
std::vector<kbm::lists::Slider> sliders_shown() {
    // The volumes go by tenths (0x004BA148).
    constexpr float kHalfStep = 0.05f;
    std::array<openrac_rac4_menu_slider, OPENRAC_RAC4_SLIDERS_MAX> filled{};
    const auto count = static_cast<std::size_t>(openrac_rac4_menu_sliders(filled.data()));
    std::vector<kbm::lists::Slider> shown;

    // Each one filled so far.
    for (std::size_t i = 0; i < count; ++i) {
        const openrac_rac4_menu_slider& s = filled[i];
        const auto same = [&](const kbm::lists::Box& b) {
            return std::abs(b.x0 - s.x0) <= 2.0f && std::abs(b.y0 - s.y0) <= 2.0f
                   && std::abs(b.x1 - s.x1) <= 2.0f && std::abs(b.y1 - s.y1) <= 2.0f;
        };

        // Only one whose track is on the screen.
        if (std::ranges::any_of(g_list.frame().boxes, same)) {
            const float width = s.x1 - s.x0;

            shown.push_back(
                {.there = true,
                 .track = {s.x0, s.y0, s.x1, s.y1},
                 .knob = s.x0 + s.value * width,
                 .reach = kHalfStep * width + 1.0f,
                 .coarse = true}
            );
        }
    }

    return shown;
}

// A `click` or a move of the pointer onto (`px`, `py`) of an item of a page of pictures. Returns
// whether it took the click.
bool item_mouse(const kbm::lists::Box& bar, bool click, bool moved, float px, float py) {
    const kbm::lists::Box* item = kbm4::item_at(g_list.frame(), bar, px, py);

    // On none, or on the selected one, whose click is Cross.
    if (item == nullptr || bar.contains(px, py)) {
        return false;
    }

    // A click goes there and confirms, a move only goes there.
    if (click && g_item.to(*item)) {
        g_item.confirm();
    } else if (click || (moved && !g_item.to(*item))) {
        g_item.start(*item, click);
    }

    return click;
}

// Out of `play` the mouse points at the menus' items: the row under it becomes the selected one, a
// click confirms it, and a click on a button's icon presses that button. A click it takes is not
// the game's Cross while its button stays down, so Cross is taken out of the actions `held`.
void menus_mouse(const Tick& t, bool play, kbm::ActionSet& held, kbm::Virtual& v) {
    float width = kbm::kScreenWidth;
    float height = kbm::kScreenHeight;
    std::array<float, 4> bar{};

    g_list.take();
    openrac_rac4_menu_screen(&width, &height);

    // In play, or turned off.
    if (play || !g_set.menu_mouse) {
        g_list.stop();
        g_item.stop();
        g_click_held = false;
        return;
    }

    const bool chosen = openrac_rac4_menu_bar(bar.data()) != 0;

    g_list.set_bar(
        chosen ? std::optional<kbm::lists::Box>({bar[0], bar[1], bar[2], bar[3]}) : std::nullopt
    );

    g_list.set_sliders(sliders_shown());

    const bool click = t.pointer && kbm::mouse_bind(g_set.binds, t, Action::MenuConfirm, true);
    const bool down = kbm::mouse_bind(g_set.binds, t, Action::MenuConfirm, false);
    const bool popup = kbm::lists::popup_up(g_list.frame());

    // A step toward the row clicked or pointed at, or its Cross.
    g_list.step(!popup, g_play.pulses);

    const kbm::lists::Box* frame = popup ? nullptr : kbm::lists::selected_bar(g_list.frame());

    // The same toward a picture.
    if (const std::uint16_t press = g_item.update(frame, g_play.pulses.idle()); press != 0) {
        g_play.pulses.push(press);
    }

    // The pointer is off the picture.
    if (!t.pointer) {
        g_list.let_go();
        return;
    }

    const float px = t.in->pointer_x * width;
    const float py = t.in->pointer_y * height;
    const bool moved = std::abs(px - g_last_px) >= 0.5f || std::abs(py - g_last_py) >= 0.5f;
    const kbm::lists::RowHit row =
        popup ? kbm::lists::RowHit{} : kbm::lists::row_at(g_list.frame(), px, py);

    g_last_px = px;
    g_last_py = py;

    // A slider is held as long as the button is.
    if (!down) {
        g_list.let_go();
    }

    const std::uint16_t icon =
        click ? kbm::lists::icon_at(g_list.frame(), px, py) : std::uint16_t{0};
    const bool dialog = popup || t.where == Context::Dialog;

    // A click on a button's icon or its words presses it; else the list has it.
    if (icon != 0) {
        g_list.stop_seek();
        g_item.stop();
        g_play.pulses.push(icon);
        g_click_held = true;
    } else if (g_list.sliding()) {
        g_list.slide(row, px, v);
    } else if (!row.hit && frame != nullptr && item_mouse(*frame, click, moved, px, py)) {
        g_click_held = true;
    } else if (g_list.point(row, click, moved, px, py, g_play.pulses)
               || (click && !kbm::lists::click_is_cross(g_list.frame(), row.list, dialog))) {
        g_click_held = true;
    }

    // The click's button is still down: its confirm presses nothing.
    g_click_held = g_click_held && down;

    if (g_click_held) {
        held &= ~kbm::bit(Action::MenuConfirm);
    }
}

// A key that moves or leaves the menu, in the actions `held`, ends the mouse's way to a row: its
// Cross must not land on another item or page.
void keys_end_seek(kbm::ActionSet held) {
    // Each action that moves or leaves.
    for (const Action a :
         {Action::MenuBack,
          Action::Pause,
          Action::MenuUp,
          Action::MenuDown,
          Action::MenuLeft,
          Action::MenuRight}) {
        // Held now: the player took over.
        if (kbm::holds(held, a)) {
            g_list.stop_seek();
            g_item.stop();
        }
    }
}

// Whether `key` moves the player, presses a button or takes a gun in play.
bool has_play_job(int key) {
    // The actions of play alone: a menu's may share their keys.
    for (int i = 0; i < kbm::kActionCount; ++i) {
        const Action a = static_cast<Action>(i);

        if (kbm::kActions[static_cast<std::size_t>(i)].group != kbm::Group::Play) {
            continue;
        }

        const kbm::Binds& binds = g_set.binds.of(a);

        // One of the action's binds is enough.
        if (std::find(binds.begin(), binds.end(), key) != binds.end()) {
            return true;
        }
    }

    return false;
}

// Whether `key` gives an order in play as a direction of the d-pad: keys alone (the wheel and the
// mouse have their own jobs in play), and none that does something else there.
bool order_key(int key) {
    return key != OPENRAC_BIND_NONE && !kbm::is_mouse(key) && !has_play_job(key);
}

// The key the icon of the d-pad's direction `action` shows: in play the first one that gives the
// order, in the menus the first one bound. OPENRAC_BIND_NONE leaves the game's icon.
int direction_key(Action action, Context where) {
    const kbm::Binds& binds = g_set.binds.of(action);

    if (where != Context::Play) {
        return binds[0];
    }

    const auto key = std::ranges::find_if(binds, order_key);

    return key != binds.end() ? *key : OPENRAC_BIND_NONE;
}

// The button icons in the game's texts as the player's keys, while they are on the keyboard and
// mouse; the game's own on the gamepad.
void show_keys(const Tick& t) {
    namespace kp = openrac::key_prompts;
    // The icons' cells by glyph code, from 0x10: the four shapes, L1, R1, L2, R2 and the sticks.
    // The d-pad's four follow, which the other games' labels do not have.
    constexpr std::array<kp::Cell, 10> kCodes =
        {kp::kCross,
         kp::kCircle,
         kp::kTriangle,
         kp::kSquare,
         kp::L1,
         kp::R1,
         kp::L2,
         kp::R2,
         kp::kLeftStick,
         kp::kRightStick};
    constexpr std::array kDirections =
        {Action::MenuLeft, Action::MenuRight, Action::MenuDown, Action::MenuUp};
    static_assert(kCodes.size() + kDirections.size() == RAC4_ICONS);
    std::array<Action, 8> actions = kbm::prompt_actions(t.where, -1);

    // Lock-strafe and first person: the shoulder buttons do other jobs (strafe_buttons.hpp).
    if (kbm::strafes(t.touch)) {
        actions[kp::L1] = Action::Jump;
        actions[kp::L2] = Action::FirstPerson;
        actions[kp::R1] = Action::Fire;
        actions[kp::R2] = Action::Crouch;
    } else if (kbm4::in_vehicle(t.touch)) {
        actions[kp::R1] = Action::Fire;
        actions[kp::kSquare] = Action::Crouch;
    }

    const kp::Labels labels = kbm::prompt_labels(g_set, actions);
    std::array<std::string, RAC4_ICONS> words;
    std::array<const char*, RAC4_ICONS> shown{};

    // Each icon's key, by its name on a key.
    for (std::size_t i = 0; i < kCodes.size(); ++i) {
        const std::string& label = labels[kCodes[i]];

        words[i] = label.empty() ? "" : openrac::keys::icon_label(label);
    }

    // All labels are empty while the game's own icons are shown: the d-pad's then too.
    const bool keys = std::ranges::any_of(labels, [](const auto& label) { return !label.empty(); });

    for (std::size_t i = 0; keys && i < kDirections.size(); ++i) {
        const int key = direction_key(kDirections[i], t.where);

        // A direction with no key keeps the game's icon.
        if (key != OPENRAC_BIND_NONE) {
            words[kCodes.size() + i] = openrac::keys::icon_label(openrac_bind_to_name(key));
        }
    }

    for (std::size_t i = 0; i < words.size(); ++i) {
        shown[i] = words[i].c_str();
    }

    openrac_menu_tab_icons(labels[kp::L2].empty() ? 0 : 1);
    openrac_rac4_key_icons(shown.data());
}

// The d-pad in play, which gives the combat bots their orders: the keys of the menus' directions,
// but for those that do something else in play (the arrows, moving by the Arrow keys preset).
std::uint16_t bot_orders(const Tick& t) {
    constexpr std::array<std::pair<Action, std::uint16_t>, 4> kOrders = {{
        {Action::MenuUp, kbm::kUp},
        {Action::MenuDown, kbm::kDown},
        {Action::MenuLeft, kbm::kLeft},
        {Action::MenuRight, kbm::kRight},
    }};
    unsigned buttons = 0;

    // The port's menu over the game and a text entry have the keys to themselves.
    if (t.where != Context::Play || t.in->overlay != 0 || t.typing) {
        return 0;
    }

    for (const auto& [action, button] : kOrders) {
        for (const int key : g_set.binds.of(action)) {
            if (order_key(key)
                && (openrac_bind_held(t.in, key) || openrac_bind_pressed(t.in, key))) {
                buttons |= button;
            }
        }
    }

    return static_cast<std::uint16_t>(buttons);
}

// The tick's pad from the keyboard and mouse, over the gamepad's `pad`.
void step(const openrac_input* in, kbm::PadState pad) {
    const Tick t = kbm::touch_tick<Tick>(in, kbm4::context_of);
    bool changed = false;
    kbm::ActionSet held = g_play.begin(*g_mod, g_set, t, changed);
    const bool play = t.where == Context::Play;
    kbm::Virtual v;

    // Another place has other items.
    if (changed) {
        g_list.stop();
        g_item.stop();
    }

    keys_end_seek(held);
    menus_mouse(t, play, held, v);

    v.held |= kbm::strafes(t.touch)       ? kbm::foot_strafe_buttons(held)
              : kbm4::in_vehicle(t.touch) ? kbm4::vehicle_buttons(held)
                                          : kbm::buttons_with_dialog(t.where, held);
    v.held = static_cast<std::uint16_t>(v.held | bot_orders(t));
    g_play.menu_steps(g_set.binds, t, held, true, play, v);
    const bool ring = g_play.quick_select(t, held, g_set, v);

    weapons(t);
    cameras(t, ring, pad.look, pad.buttons, v);
    g_play.pad = v;
    show_keys(t);
}

// Takes the host's pad read for `port`: fills the `size` bytes of `report` from this tick's keys
// and mouse.
void on_pad(int port, std::uint8_t* report, int size) {
    g_play.read_online_pad(*g_mod, port, report, size, step);
}

// Loads the mod on Deadlocked: resets the state and hooks the cameras, the guns and the pad.
// Throws on another game or an old port.
void load(openrac::Mod& mod) {
    // This build is for Deadlocked alone.
    if (mod.game() != "rac4") {
        throw openrac::Error("this is Deadlocked's keyboard and mouse");
    }

    // The keyboard and mouse need the port's input interface.
    if (!mod.has_input()) {
        throw openrac::Error("needs OpenRAC with mod interface 1.3 (the keyboard and mouse)");
    }

    g_mod = &mod;
    g_set = kbm::read_settings(mod, 60.0f);
    g_play.reset();
    g_cams.reset();
    g_weapons = {};
    g_list = {};
    g_item.stop();
    g_click_held = false;
    g_gun_left = g_gun_down = 0.0f;
    g_look_limit = kbm::kFirstPersonTiltLimit;
    mod.take_input(OPENRAC_INPUT_KEYBOARD | OPENRAC_INPUT_MOUSE);
    openrac_rac4_set_follow_mouse(
        [](std::uint32_t camera, std::uint32_t turn, std::uint32_t tilt, const float up[3]) {
            kbm::follow_camera_mouse(
                g_mod->memory(),
                g_cams,
                g_cams.take_follow(g_play.tick),
                g_set.look,
                false,
                camera,
                turn,
                tilt,
                {up[0], up[1], up[2]}
            );
        }
    );
    openrac_rac4_set_free_look([](std::uint32_t state) {
        kbm::free_look_mouse(
            g_mod->memory(), g_cams, g_cams.take_aim(g_play.tick), g_set.look, g_look_limit, state
        );
    });
    openrac_rac4_set_gun_mouse(gun_mouse);
    openrac::frontend::set_mouse_turn(picture_turn);
    kbm::hook_ticks(mod, [] { g_set = kbm::read_settings(*g_mod, 60.0f); }, on_pad);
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
