// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#ifndef __SWITCH__
#include <SDL3/SDL.h>
#else
// The Switch portlibs provide SDL2. Keep the frontend's small SDL3-facing
// surface explicit, rather than pretending the two complete APIs are identical.
#define SDL_Event SDL2_Event
#define SDL_KeyboardEvent SDL2_KeyboardEvent
#define SDL_GetWindowSize SDL2_GetWindowSize
#define SDL_GetMouseState SDL2_GetMouseState
#define SDL_AddEventWatch SDL2_AddEventWatch
#include <SDL2/SDL.h>
#undef SDL_Event
#undef SDL_KeyboardEvent
#undef SDL_GetWindowSize
#undef SDL_GetMouseState
#undef SDL_AddEventWatch
// Renaming the declarations must still link to SDL2's original C symbols.
extern "C" void SDL2_GetWindowSize(SDL_Window*, int*, int*) __asm__("SDL_GetWindowSize");
extern "C" Uint32 SDL2_GetMouseState(int*, int*) __asm__("SDL_GetMouseState");
// SDL3's keyboard event, which the shared frontend reads (its scancode, keyboard and raw code too).
struct SDL_KeyboardEvent {
    Uint32 type;
    Uint32 reserved;
    Uint64 timestamp;
    Uint32 windowID;
    Uint32 which;
    SDL_Scancode scancode;
    SDL_Keycode key;
    Uint16 mod;
    Uint16 raw;
    bool down;
    bool repeat;
};
union SDL_Event {
    Uint32 type;
    SDL_KeyboardEvent key;
    struct { Uint32 type; int data1, data2; } window;
};
enum {
    SDL_EVENT_QUIT = SDL_QUIT,
    SDL_EVENT_KEY_DOWN = SDL_KEYDOWN,
    SDL_EVENT_MOUSE_BUTTON_DOWN = SDL_MOUSEBUTTONDOWN,
    SDL_EVENT_GAMEPAD_BUTTON_DOWN = SDL_CONTROLLERBUTTONDOWN,
    SDL_EVENT_FINGER_DOWN = SDL_FINGERDOWN,
    SDL_EVENT_WINDOW_DISPLAY_CHANGED = 0x10001,
    SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED,
    SDL_EVENT_DISPLAY_DESKTOP_MODE_CHANGED,
    SDL_EVENT_WINDOW_ENTER_FULLSCREEN,
    SDL_EVENT_WINDOW_LEAVE_FULLSCREEN,
    SDL_EVENT_WINDOW_RESIZED,
    SDL_EVENT_WINDOW_FOCUS_LOST,
    SDL_EVENT_WINDOW_FOCUS_GAINED,
    SDL_EVENT_WILL_ENTER_BACKGROUND,      // never sent on the Switch
    SDL_EVENT_DID_ENTER_FOREGROUND,       // never sent on the Switch
    SDL_EVENT_WINDOW_HDR_STATE_CHANGED,   // never sent on the Switch
    SDL_KMOD_ALT = KMOD_ALT
};
inline constexpr SDL_Keymod SDL_KMOD_NONE = KMOD_NONE;
inline constexpr Uint32 SDL_WINDOW_OCCLUDED = 0;  // SDL2 has no such flag
using SDL_DisplayID = Uint32;
// The one display, numbered from 1 as SDL3 numbers them (0 is none).
inline SDL_DisplayID SDL_GetDisplayForWindow(SDL_Window*) { return 1; }
inline const char* SDL_GetDisplayName(SDL_DisplayID) { return "Switch"; }
inline void SDL_DelayNS(Uint64 ns) { SDL_Delay(static_cast<Uint32>((ns + 999999) / 1000000)); }
// The port's own event watches, called by platform::poll_event (platform/switch/graphics.cpp): a press
// on the pad, which SDL2 does not see here, and the quit.
using SDL3_EventWatch = bool (*)(void*, SDL_Event*);
bool SDL_AddEventWatch(SDL3_EventWatch watch, void* user);
void SDL_RemoveEventWatch(SDL3_EventWatch watch, void* user);
// Whether the calling thread is the one the program started on.
bool SDL_IsMainThread();
// TIME_CRITICAL: ahead of the port's other threads, on any core of the process.
bool SDL_SetCurrentThreadPriority(SDL_ThreadPriority priority);
#define SDL_HINT_AUDIO_DRIVER "SDL_AUDIODRIVER"
inline Uint64 SDL_GetTicksNS() { return SDL_GetTicks64() * 1000000ull; }
// Only the quit event crosses over to SDL2's queue (the exit menu's).
inline bool SDL_PushEvent(SDL_Event* event) {
    if (event == nullptr || event->type != SDL_EVENT_QUIT) return false;
    SDL2_Event quit{};
    quit.type = SDL_QUIT;
    return SDL_PushEvent(&quit) >= 0;
}
inline bool SDL_GetWindowSize(SDL_Window* w, int* x, int* y) {
    SDL2_GetWindowSize(w, x, y); return true;
}
inline bool SDL_GetWindowSafeArea(SDL_Window* w, SDL_Rect* r) {
    r->x = r->y = 0; SDL2_GetWindowSize(w, &r->w, &r->h); return true;
}
inline Uint32 SDL_GetMouseState(float* x, float* y) {
    int a = 0, b = 0; auto result = SDL2_GetMouseState(&a, &b);
    *x = static_cast<float>(a); *y = static_cast<float>(b); return result;
}
inline bool SDL_GetWindowRelativeMouseMode(SDL_Window*) { return SDL_GetRelativeMouseMode() == SDL_TRUE; }
inline bool SDL_SetWindowRelativeMouseMode(SDL_Window*, bool value) {
    return SDL_SetRelativeMouseMode(value ? SDL_TRUE : SDL_FALSE) == 0;
}
#endif
