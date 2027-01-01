// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
// The Switch portlibs provide SDL2. Upstream headers that include <SDL3/SDL.h> get the port's
// small SDL3-facing surface (platform/sdl.h) and the SDL3 names their declarations use, mapped to
// SDL2's. Only what the shared headers need: the Switch's own input and window code is SDL2.
#pragma once
#include "../../../sdl.h"  // platform/sdl.h

using SDL_GamepadButton = SDL_GameControllerButton;
using SDL_GamepadAxis = SDL_GameControllerAxis;
struct SDL_Gamepad;  // never opened: the Switch reads its pads through libnx (platform/switch/input.h)
using SDL_KeyboardID = Uint32;
using SDL_MouseID = Uint32;
using SDL_SensorID = Sint32;
// SDL3 counts 26 buttons (five more misc ones than SDL2): arrays by it hold all of them.
inline constexpr int SDL_GAMEPAD_BUTTON_COUNT = 26;
inline constexpr int SDL_GAMEPAD_AXIS_COUNT = SDL_CONTROLLER_AXIS_MAX;

// SDL3's gamepad names: the same numbers as SDL2's game controller ones (SDL3 renamed them by
// position: south, east, west, north).
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_INVALID = SDL_CONTROLLER_BUTTON_INVALID;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_SOUTH = SDL_CONTROLLER_BUTTON_A;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_EAST = SDL_CONTROLLER_BUTTON_B;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_WEST = SDL_CONTROLLER_BUTTON_X;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_NORTH = SDL_CONTROLLER_BUTTON_Y;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_BACK = SDL_CONTROLLER_BUTTON_BACK;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_GUIDE = SDL_CONTROLLER_BUTTON_GUIDE;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_START = SDL_CONTROLLER_BUTTON_START;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_LEFT_STICK = SDL_CONTROLLER_BUTTON_LEFTSTICK;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_RIGHT_STICK = SDL_CONTROLLER_BUTTON_RIGHTSTICK;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_LEFT_SHOULDER = SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_DPAD_UP = SDL_CONTROLLER_BUTTON_DPAD_UP;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_DPAD_DOWN = SDL_CONTROLLER_BUTTON_DPAD_DOWN;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_DPAD_LEFT = SDL_CONTROLLER_BUTTON_DPAD_LEFT;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_DPAD_RIGHT = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_MISC1 = SDL_CONTROLLER_BUTTON_MISC1;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1 = SDL_CONTROLLER_BUTTON_PADDLE1;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_LEFT_PADDLE1 = SDL_CONTROLLER_BUTTON_PADDLE2;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2 = SDL_CONTROLLER_BUTTON_PADDLE3;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_LEFT_PADDLE2 = SDL_CONTROLLER_BUTTON_PADDLE4;
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_TOUCHPAD = SDL_CONTROLLER_BUTTON_TOUCHPAD;
// SDL3's further misc buttons, by SDL3's numbers (SDL2 has none: never reported here).
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_MISC2 = static_cast<SDL_GamepadButton>(21);
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_MISC3 = static_cast<SDL_GamepadButton>(22);
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_MISC4 = static_cast<SDL_GamepadButton>(23);
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_MISC5 = static_cast<SDL_GamepadButton>(24);
inline constexpr SDL_GamepadButton SDL_GAMEPAD_BUTTON_MISC6 = static_cast<SDL_GamepadButton>(25);
inline constexpr SDL_GamepadAxis SDL_GAMEPAD_AXIS_INVALID = SDL_CONTROLLER_AXIS_INVALID;
inline constexpr SDL_GamepadAxis SDL_GAMEPAD_AXIS_LEFTX = SDL_CONTROLLER_AXIS_LEFTX;
inline constexpr SDL_GamepadAxis SDL_GAMEPAD_AXIS_LEFTY = SDL_CONTROLLER_AXIS_LEFTY;
inline constexpr SDL_GamepadAxis SDL_GAMEPAD_AXIS_RIGHTX = SDL_CONTROLLER_AXIS_RIGHTX;
inline constexpr SDL_GamepadAxis SDL_GAMEPAD_AXIS_RIGHTY = SDL_CONTROLLER_AXIS_RIGHTY;
inline constexpr SDL_GamepadAxis SDL_GAMEPAD_AXIS_LEFT_TRIGGER = SDL_CONTROLLER_AXIS_TRIGGERLEFT;
inline constexpr SDL_GamepadAxis SDL_GAMEPAD_AXIS_RIGHT_TRIGGER = SDL_CONTROLLER_AXIS_TRIGGERRIGHT;

// Keyboard names.
inline constexpr int SDL_SCANCODE_COUNT = SDL_NUM_SCANCODES;
inline constexpr SDL_Keymod SDL_KMOD_CTRL = KMOD_CTRL;
inline constexpr SDL_Keymod SDL_KMOD_SHIFT = KMOD_SHIFT;
// SDL3's key lookup takes the modifiers and whether it is for a key event; SDL2's, the scancode.
inline SDL_Keycode SDL_GetKeyFromScancode(SDL_Scancode scancode, SDL_Keymod, bool) {
    return SDL_GetKeyFromScancode(scancode);
}

