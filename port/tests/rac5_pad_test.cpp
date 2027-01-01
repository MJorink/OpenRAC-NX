// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Size Matters' pad library (game/rac5-ntsc/host/pad.c) with real gamepads behind it: SDL's
// virtual ones, read by the port's input (platform/input.h) and the shared pad report
// (game/common/lib/pad.c). The test asks as the game's modules do, once a frame for each port:
// the state, the analog mode, the packet, the state again and the motors. The places in the
// packet are those pad.c's file comment states; the ports follow from docs/port/CONTROLS.md,
// section 5.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>

#include <SDL3/SDL.h>

#include "game/common/lib/pad_report.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "platform/input.h"
#include "tests/check.h"

// The functions under test, by the names the game calls them by.
// NOLINTBEGIN(readability-identifier-naming,bugprone-reserved-identifier): the game's functions
// keep the decompilation's names (8.1)
extern "C" {
int game_scePadInit(int mode);
int game_scePadPortOpen(int port, int slot, gaddr work);
int game_scePadGetState(int port, int slot);
int game_scePadRead(int port, int slot, gaddr data);
int game_scePadSetMainMode(int port, int slot, int mode, int lock);
int game_scePadSetActAlign(int port, int slot, gaddr data);
int game_scePadSetActDirect(int port, int slot, gaddr data);
}

// NOLINTEND(readability-identifier-naming,bugprone-reserved-identifier)

// No game over a network here (game/rac5-ntsc/host/coop.h).
extern "C" {
int rac5_coop_on(void) {
    return 0;
}

void rac5_coop_pads_read(void) {}

int rac5_coop_report(int /*port*/, std::uint8_t* /*report*/) {
    return 0;
}

int rac5_coop_motor(int /*port*/) {
    return -1;
}
}

namespace {

using openrac::platform::Button;
using openrac::platform::Input;
using openrac::platform::MotorCommand;

constexpr int kStable = 6;           // scePadGetState's answer for a controller ready to be read
constexpr int kAbsent = 0;           // and for none
constexpr int kLevelForOne = 1;      // a level for one player
constexpr int kLevelForTwo = 16;     // the first level for two
constexpr gaddr kPacket = 0x100;     // where the test has the packet read to
constexpr gaddr kMotorBytes = 0x40;  // where it keeps the six motor bytes
constexpr std::uint8_t kAnalogKind = 0x73;

// What a virtual gamepad's motors were last told.
struct Felt {
    Uint16 low = 0;   // The low-frequency motor's strength.
    Uint16 high = 0;  // The high-frequency motor's strength.
};

// What stands behind the C contract while a test runs.
struct Host {
    Input input;                           // The port's input.
    std::vector<std::uint8_t> ram;         // The game's memory.
    int level = kLevelForOne;              // The module loaded.
    int samples = 0;                       // How often the buttons were read.
    std::array<MotorCommand, 2> motors{};  // The motor values last sent to each port.

    // Memory enough for the packet and the motor bytes.
    Host() : ram(0x1000) {}
};

// The C functions below carry no context pointer.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): a C contract (11.4)
Host* g_host = nullptr;

// Plugs in a virtual gamepad called `name`, whose motors write into `felt` when it is given (it
// outlives the gamepad), and returns its id.
SDL_JoystickID attach(const char* name, Felt* felt = nullptr) {
    SDL_VirtualJoystickDesc desc;

    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = name;
    desc.userdata = felt;

    // SDL calls it on the test's thread when the input sets the motors.
    if (felt != nullptr) {
        desc.Rumble = [](void* userdata, Uint16 low, Uint16 high) {
            *static_cast<Felt*>(userdata) = {low, high};
            return true;
        };
    }

    return SDL_AttachVirtualJoystick(&desc);
}

// The events SDL has, handed to the input as the window's loop does, and the pads read.
void pump() {
    SDL_UpdateJoysticks();
    SDL_Event event;

    // Every queued event is handed over; the loop ends when SDL has none left.
    while (SDL_PollEvent(&event)) {
        g_host->input.handle_event(event);
    }

    g_host->input.update();
}

// Presses (`down`) or lets go of `button` on gamepad `id`.
void hold(SDL_JoystickID id, SDL_GamepadButton button, bool down) {
    SDL_SetJoystickVirtualButton(SDL_GetJoystickFromID(id), button, down);
    pump();
}

// Moves `axis` of gamepad `id` to `value`.
void move(SDL_JoystickID id, SDL_GamepadAxis axis, std::int16_t value) {
    SDL_SetJoystickVirtualAxis(SDL_GetJoystickFromID(id), axis, value);
    pump();
}

// Unplugs gamepad `id`.
void unplug(SDL_JoystickID id) {
    SDL_DetachVirtualJoystick(id);
    pump();
}

// Starts the module `level` as the game does: the library, the two ports, and the motors' order
// (the small motor's byte, the large one's, four without one).
void start_module(int level) {
    constexpr std::array<std::uint8_t, 6> kOrder{0, 1, 0xFF, 0xFF, 0xFF, 0xFF};

    g_host->level = level;
    CHECK(game_scePadInit(0) == 1);

    // Both ports are opened, whether or not there is a controller.
    for (int port = 0; port < 2; ++port) {
        CHECK(game_scePadPortOpen(port, 0, 0) == 1);
        std::copy(kOrder.begin(), kOrder.end(), g_host->ram.begin() + kMotorBytes);
        CHECK(game_scePadSetActAlign(port, 0, kMotorBytes) == 1);
    }
}

// What a module reads of one port in a frame.
struct Frame {
    int state = kAbsent;                   // What it is told of the controller.
    std::uint8_t kind = 0;                 // The packet's kind of controller.
    std::uint16_t buttons = 0xFFFF;        // The buttons, a clear bit for a held one.
    std::array<std::uint8_t, 4> sticks{};  // The right stick's x and y, the left one's.

    // Whether `button` is held.
    [[nodiscard]] bool held(Button button) const {
        return (buttons & static_cast<std::uint16_t>(button)) == 0;
    }
};

// Reads `port` as the modules' own update does.
Frame read_port(int port) {
    Frame frame;

    frame.state = game_scePadGetState(port, 0);

    // Only a controller that is there is read.
    if (frame.state != kStable) {
        return frame;
    }

    CHECK(game_scePadSetMainMode(port, 0, 1, 3) == 1);  // the analog mode, locked
    CHECK(game_scePadRead(port, 0, kPacket) == 32);     // the packet's size
    const std::uint8_t* const packet = g_host->ram.data() + kPacket;

    frame.kind = packet[1];
    frame.buttons = static_cast<std::uint16_t>(packet[2] | (packet[3] << 8));
    std::copy(packet + 4, packet + 8, frame.sticks.begin());

    return frame;
}

// Sends `large` to the large motor of `port` as a level does each frame, once it has asked for the
// state again.
void shake(int port, std::uint8_t large) {
    // A level sends nothing to a controller that is not there.
    if (game_scePadGetState(port, 0) == kStable) {
        g_host->ram[kMotorBytes] = 0;
        g_host->ram[kMotorBytes + 1] = large;
        CHECK(game_scePadSetActDirect(port, 0, kMotorBytes) == 1);
    }
}

// Every button of the gamepad is the game's button at its place, alone.
void test_each_button_reaches_the_packet() {
    struct Pair {
        SDL_GamepadButton pressed;  // On the gamepad.
        Button read;                // In the packet.
    };

    constexpr std::array<Pair, 14> kPairs{
        {{SDL_GAMEPAD_BUTTON_SOUTH, Button::Cross},
         {SDL_GAMEPAD_BUTTON_EAST, Button::Circle},
         {SDL_GAMEPAD_BUTTON_WEST, Button::Square},
         {SDL_GAMEPAD_BUTTON_NORTH, Button::Triangle},
         {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, Button::L1},
         {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, Button::R1},
         {SDL_GAMEPAD_BUTTON_LEFT_STICK, Button::L3},
         {SDL_GAMEPAD_BUTTON_RIGHT_STICK, Button::R3},
         {SDL_GAMEPAD_BUTTON_START, Button::Start},
         {SDL_GAMEPAD_BUTTON_BACK, Button::Select},
         {SDL_GAMEPAD_BUTTON_DPAD_UP, Button::Up},
         {SDL_GAMEPAD_BUTTON_DPAD_DOWN, Button::Down},
         {SDL_GAMEPAD_BUTTON_DPAD_LEFT, Button::Left},
         {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, Button::Right}}
    };
    Host host;

    g_host = &host;
    openrac_guest_base = host.ram.data();
    const SDL_JoystickID a = attach("a");

    pump();
    start_module(kLevelForOne);

    // Pressed, each is the only one held; let go, none is.
    for (const Pair& pair : kPairs) {
        hold(a, pair.pressed, true);
        const Frame frame = read_port(0);

        CHECK(frame.state == kStable && frame.kind == kAnalogKind);
        CHECK(frame.buttons == static_cast<std::uint16_t>(~static_cast<unsigned>(pair.read)));
        hold(a, pair.pressed, false);
        CHECK(read_port(0).buttons == 0xFFFF);
    }

    unplug(a);
}

// Both sticks reach both ends of both axes, and the triggers are the second shoulder buttons.
void test_sticks_and_triggers_reach_the_packet() {
    Host host;

    g_host = &host;
    openrac_guest_base = host.ram.data();
    const SDL_JoystickID a = attach("a");

    pump();
    start_module(kLevelForOne);
    CHECK((read_port(0).sticks == std::array<std::uint8_t, 4>{0x80, 0x80, 0x80, 0x80}));
    move(a, SDL_GAMEPAD_AXIS_RIGHTX, 32'767);
    move(a, SDL_GAMEPAD_AXIS_LEFTY, -32'768);
    CHECK((read_port(0).sticks == std::array<std::uint8_t, 4>{0xFF, 0x80, 0x80, 0x00}));
    move(a, SDL_GAMEPAD_AXIS_RIGHTX, 0);
    move(a, SDL_GAMEPAD_AXIS_LEFTY, 0);
    move(a, SDL_GAMEPAD_AXIS_RIGHTY, 32'767);
    move(a, SDL_GAMEPAD_AXIS_LEFTX, -32'768);
    CHECK((read_port(0).sticks == std::array<std::uint8_t, 4>{0x80, 0xFF, 0x00, 0x80}));
    move(a, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32'767);
    CHECK(read_port(0).held(Button::L2) && !read_port(0).held(Button::R2));
    move(a, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32'767);
    CHECK(read_port(0).held(Button::L2) && read_port(0).held(Button::R2));
    unplug(a);
}

// A frame reads the buttons once, though it asks for the state twice: a mod or a menu that takes a
// press from the report sees each one once.
void test_a_frame_reads_the_buttons_once() {
    Host host;

    g_host = &host;
    openrac_guest_base = host.ram.data();
    const SDL_JoystickID a = attach("a");

    pump();
    start_module(kLevelForOne);
    host.samples = 0;
    CHECK(read_port(0).state == kStable);
    shake(0, 0);
    CHECK(host.samples == 1);
    unplug(a);
}

// What a level asks of the large motor shakes the gamepad of its own player, and stops with it.
void test_the_large_motor_shakes_its_own_gamepad() {
    Host host;
    Felt first;
    Felt second;

    g_host = &host;
    openrac_guest_base = host.ram.data();
    const SDL_JoystickID a = attach("a", &first);
    const SDL_JoystickID b = attach("b", &second);

    pump();
    start_module(kLevelForTwo);
    shake(1, 200);
    CHECK((host.motors[1] == MotorCommand{false, 200}));
    pump();
    CHECK(second.low > 0 && first.low == 0 && first.high == 0);
    shake(1, 0);

    // The shaped motor fades over a few frames; a second is far past them.
    for (int i = 0; i < 20 && second.low != 0; ++i) {
        SDL_Delay(50);
        pump();
    }

    CHECK(second.low == 0 && second.high == 0);
    unplug(a);
    unplug(b);
}

// Two gamepads play a level for two, each on its own port; the second port has nobody without one.
void test_two_gamepads_play_a_level_for_two() {
    Host host;

    g_host = &host;
    openrac_guest_base = host.ram.data();
    const SDL_JoystickID a = attach("a");

    pump();
    start_module(kLevelForTwo);
    CHECK(host.input.local_players() == 2);
    CHECK(read_port(0).state == kStable && read_port(1).state == kAbsent);
    const SDL_JoystickID b = attach("b");

    pump();
    hold(b, SDL_GAMEPAD_BUTTON_SOUTH, true);
    CHECK(read_port(1).held(Button::Cross) && !read_port(0).held(Button::Cross));
    move(b, SDL_GAMEPAD_AXIS_LEFTX, 32'767);
    CHECK(read_port(1).sticks[2] == 0xFF && read_port(0).sticks[2] == 0x80);
    hold(a, SDL_GAMEPAD_BUTTON_EAST, true);
    CHECK(read_port(0).held(Button::Circle) && !read_port(1).held(Button::Circle));
    unplug(b);
    CHECK(read_port(1).state == kAbsent && read_port(0).held(Button::Circle));
    // The next level for one player has one player again.
    start_module(kLevelForOne);
    CHECK(host.input.local_players() == 1);
    unplug(a);
}

// The first player's gamepad pulled out is gone for one frame, which the game's message comes from,
// though the keyboard takes over; the frame after, somebody plays.
void test_a_gamepad_pulled_out_is_missed_once() {
    Host host;

    g_host = &host;
    openrac_guest_base = host.ram.data();
    SDL_JoystickID a = attach("a");

    pump();
    start_module(kLevelForOne);
    CHECK(read_port(0).state == kStable);
    shake(0, 0);
    unplug(a);
    CHECK(read_port(0).state == kAbsent);
    shake(0, 0);
    CHECK(read_port(0).state == kStable);
    shake(0, 0);
    // Back again, it is there at once.
    a = attach("a");
    pump();
    hold(a, SDL_GAMEPAD_BUTTON_SOUTH, true);
    CHECK(read_port(0).held(Button::Cross));
    unplug(a);
    // A module that starts without one has missed nothing.
    start_module(kLevelForOne);
    CHECK(read_port(0).state == kStable);
}

}  // namespace

// The C contract, answered by the port's input as the window answers it.

int openrac_game_pad(int port, uint16_t* buttons, uint8_t analog[4]) {
    const openrac::platform::Pad& pad = g_host->input.pad(port);

    ++g_host->samples;
    *buttons = pad.buttons;
    analog[0] = pad.right_x;
    analog[1] = pad.right_y;
    analog[2] = pad.left_x;
    analog[3] = pad.left_y;
    g_host->input.taps_read(port);

    return 1;
}

void openrac_game_pad_after_mods(int /*port*/, uint8_t* /*report*/, int /*size*/) {}

int openrac_game_player_input(int port, char* /*name*/, int /*size*/) {
    return static_cast<int>(g_host->input.player_input(port));
}

int openrac_game_controller(int port) {
    return g_host->input.controller(port) != nullptr ? 1 : 0;
}

void openrac_game_local_players(int count) {
    g_host->input.set_local_players(count);
}

int openrac_game_loaded_overlay(void) {
    return g_host->level;
}

void openrac_game_set_motors(int port, int small_motor, int large_motor) {
    const MotorCommand command{small_motor != 0, static_cast<std::uint8_t>(large_motor)};

    g_host->motors[static_cast<std::size_t>(port)] = command;
    g_host->input.set_motors(port, command);
}

// Runs each check with SDL's virtual gamepads and a window of its dummy driver.
int main() {
    // Only the test's own gamepads: the machine's are not looked for.
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
    SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_GAMEINPUT, "0");
    // SDL's dummy driver shows nothing, lists no keyboard and gives its window the focus.
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);

    // Without SDL's gamepads and a window to have the focus, no check can run.
    if (!SDL_Init(SDL_INIT_GAMEPAD | SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window* const window = SDL_CreateWindow("pads", 64, 64, 0);

    CHECK(window != nullptr && SDL_GetKeyboardFocus() == window);
    test_each_button_reaches_the_packet();
    test_sticks_and_triggers_reach_the_packet();
    test_a_frame_reads_the_buttons_once();
    test_the_large_motor_shakes_its_own_gamepad();
    test_two_gamepads_play_a_level_for_two();
    test_a_gamepad_pulled_out_is_missed_once();
    SDL_DestroyWindow(window);
    SDL_Quit();

    return openrac::test::result();
}
