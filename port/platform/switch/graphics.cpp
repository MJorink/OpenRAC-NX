// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The Switch's window, pads and event pump behind platform/window.h, input.h and pump.h: deko3d
// (polaris/backends/dkgl) under Polaris's OpenGL backend, the pads through libnx, SDL2's events.
#include "platform/sdl.h"

#include <switch.h>

#include <bit>
#include <mutex>
#include <vector>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

#include "common/log.h"
#include "common/stats.h"
#include "platform/input.h"
#include "platform/opengl_context.h"
#include "platform/pump.h"
#include "platform/switch/clocks.h"
#include "platform/switch/input.h"
#include "platform/switch/overlay_stats.h"
#include "platform/window.h"
#include "polaris/backends/dkgl/dkgl.h"
#include "polaris/backends/opengl/opengl.h"

namespace openrac::platform {
namespace {

// Replaces a report on the card with `text`.
void write_report(const char* path, const std::string& text, const char* mode = "w") {
    if (std::FILE* report = std::fopen(path, mode)) {
        std::fprintf(report, "%s\n", text.c_str());
        std::fclose(report);
    }
}

// The buttons (active high) that read as let go until they are let go (Input::hold_back_held).
std::uint16_t g_held_back = 0;

// The console's own controller, as the menus name it.
const Device kPad{.id = "switch", .name = "Nintendo Switch controller", .player = 0};

}  // namespace

// The window goes with deko3d: there is no context of SDL's (~Window needs the type whole).
OpenGlContext::~OpenGlContext() = default;

// ---- SDL and the displays ----

Platform::Platform(unsigned systems) {
    Uint32 flags = 0;

    if (systems & kVideo) {
        flags |= SDL_INIT_VIDEO;
    }

    m_ok = SDL_Init(flags) == 0;

    if (!m_ok) {
        m_error = SDL_GetError();
    }

    // The clocks: logged, and set only when env.txt asks (platform/switch/clocks.h).
    switch_clocks::start();
}

Platform::~Platform() {
    switch_clocks::stop();
    overlay_stats::shutdown();
    SDL_Quit();
}

void Platform::use_offscreen_video() {}
bool Platform::display_available() { return true; }
void prefer_discrete_gpu() {}
void set_app_metadata(const char*, const char*) {}
void install_app_menus(bool) {}
GraphicsApi chosen_graphics() { return GraphicsApi::OpenGl; }

std::vector<DisplayInfo> displays() {
    return {{"Switch", 1280, 720, 60.0f}};
}

// ---- The window ----

std::unique_ptr<Window> Window::open(const WindowConfig& config, std::string& error) {
    auto out = std::unique_ptr<Window>(new Window);

    if (out->open_opengl(config, error)) {
        return out;
    }

    log::error("Switch deko3d unavailable: {}", error);
    write_report("sdmc:/switch/openrac/deko3d-startup.log", "deko3d startup failed: " + error);

    return nullptr;
}

// Polaris's OpenGL backend, with deko3d carrying out its calls.
bool Window::open_opengl(const WindowConfig& config, std::string& error) {
    if (R_FAILED(nwindowSetDimensions(nwindowGetDefault(), 1280, 720))) {
        error = "Could not size the native Switch window";
        return false;
    }

    dkgl::Config dk;

    dk.native_window = nwindowGetDefault();
    dk.width = 1280;
    dk.height = 720;
    dk.vsync = config.vsync;

    if (!dkgl::open(dk, error)) {
        return false;
    }

    m_deko3d = true;

    // No folder of built programs (they come precompiled), and no thread of its own: the render
    // worker records the world and presents it (Limits::any_thread).
    if (!renderer::gpu::opengl::open(&dkgl::get_proc, {}, error, true)) {
        dkgl::close();
        m_deko3d = false;
        return false;
    }

    // OPENRAC_DK_PASS_TIMING: the renderer's timed sections become dkgl's passes, whose times are in
    // its own log lines.
    if (dkgl::pass_timing_enabled()) {
        stats::set_gpu_hooks(
            {.begin =
                 [](std::uint64_t serial, int section) {
                     dkgl::pass_begin(stats::gpu_section_name(serial, section));
                     return true;
                 },
             .end = [] { dkgl::pass_end(); },
             .poll = [] {}}
        );
    }

    m_mode = DisplayMode::Borderless;
    m_device_name = dkgl::device_name();
    write_report(
        "sdmc:/switch/openrac/deko3d-startup.log",
        dkgl::api_version() + "\n" + m_device_name + "\n" + dkgl::driver_version()
    );

    return true;
}

Window::~Window() {
    close_graphics();
}

void Window::close_graphics() {
    if (m_deko3d) {
        renderer::gpu::opengl::close();
        dkgl::close();
        m_deko3d = false;
    }
}

bool Window::set_display_mode(DisplayMode, int) { return true; }
bool Window::take_screen() { return false; }

SwapInterval Window::set_swap_interval(SwapInterval interval) {
    const bool wait = interval == SwapInterval::VSync || interval == SwapInterval::Adaptive;

    return dkgl::set_swap_interval(wait ? 1 : 0) == 0 ? SwapInterval::Immediate
                                                      : SwapInterval::VSync;
}

float Window::refresh_rate() const { return 60.0f; }
bool Window::focused() const { return true; }
void Window::set_icon(const unsigned char*, int, int) {}

void Window::swap() {
    const auto before = dkgl::accepted_presents();

    dkgl::present();
    m_last_swap_presented = dkgl::accepted_presents() > before;

    if (!dkgl::presentation_error().empty()) {
        write_report("sdmc:/switch/openrac/deko3d-runtime.log", dkgl::presentation_error(), "a");
        throw std::runtime_error(dkgl::presentation_error());
    }
}

// deko3d presents a picture of its own size: the drawable's changes nothing.
void Window::swap(int, int) { swap(); }
// A swap that does not wait is shown at the next refresh (FIFO-like), never torn in at once.
bool Window::swap_shows_at_once() const { return false; }
void Window::set_low_latency(bool) {}
// No HDR output on the Switch: the picture is SDR.
hdr::Display Window::hdr_display() const { return {}; }
void Window::set_hdr(hdr::Output, const hdr::Levels&) {}
hdr::Output Window::hdr_output() const { return hdr::Output::Sdr; }
bool Window::hdr_offered() const { return false; }
double Window::latency_sleep(std::chrono::steady_clock::time_point) { return 0.0; }
void Window::latency_begin(double) {}

void Window::drawable_size(int& w, int& h) const {
    u32 width = 1280, height = 720;

    nwindowGetDimensions(nwindowGetDefault(), &width, &height);
    w = static_cast<int>(width);
    h = static_cast<int>(height);
}

// The Vulkan hooks mods use: the Switch builds no Vulkan context.
void set_vulkan_setup(const VulkanSetup&) {}
VulkanNative vulkan_native() { return {}; }
bool copy_to_vulkan_image(unsigned, void*, std::uint32_t, int, int) { return false; }

// ---- The pads, read through libnx (platform/switch/input.h): port 0 alone ----

Input::~Input() = default;
void Input::handle_event(const SDL_Event&) {}

void Input::refresh_pads() {
    auto& p = m_pads[0];
    std::uint8_t analog[4];

    p.connected = switch_read_pad(0, &p.buttons, analog) != 0;
    p.right_x = analog[0];
    p.right_y = analog[1];
    p.left_x = analog[2];
    p.left_y = analog[3];
    g_held_back &= static_cast<std::uint16_t>(~p.buttons);
    p.buttons |= g_held_back;

    // Plus and Minus together open the port's menu, and the game does not see them.
    if (m_menu_chord_on) {
        p.buttons = m_menu_chord[0].filter(p.buttons, SDL_GetTicksNS());
    }
}

void Input::update() {
    refresh_pads();

    auto& p = m_pads[0];

    // The pressure of each button, from whether it is held.
    for (unsigned bit = 0; bit < 16; ++bit) {
        const auto button = static_cast<Button>(1u << bit);

        p.set(button, p.held(button));
    }

    if (m_devices.empty()) {
        m_devices.push_back(kPad);
    }

    ++m_km.tick;
    m_km.focused = true;
}

void Input::taps_read(int port) { m_menu_chord[static_cast<std::size_t>(port)].read(); }

void Input::set_menu_chord(bool on) {
    if (on != m_menu_chord_on) {
        m_menu_chord_on = on;
        m_menu_chord = {};
    }
}

bool Input::take_menu_chord() { return m_menu_chord[0].take_fired(); }

void Input::hold_back_held() {
    std::uint16_t buttons = 0xFFFF;
    std::uint8_t analog[4];

    m_menu_chord[0].reset();
    switch_read_pad(0, &buttons, analog);
    g_held_back = static_cast<std::uint16_t>(~buttons);
}

// Rumble, the mouse, typing, the gyro and the choice of controllers: the Switch port has none.
void Input::set_motors(int, const MotorCommand&) {}
void Input::set_extra_motors(const void*, int, const MotorCommand&) {}
void Input::drop_extra_motors(const void*) {}
MotorCommand Input::motors_now(int) const { return {}; }
void Input::stop_rumble() {}
void Input::mouse_rate(float& vx, float& vy) const { vx = vy = 0.0f; }
void Input::pull_raw_mouse() {}
void Input::set_gyro_options(const GyroOptions&) {}
void Input::set_typing(bool on) { m_typing = on; }
int Input::take_typed(std::uint32_t*, int) { return 0; }
void Input::set_captured(bool) {}
void Input::begin_capture() {}
void Input::end_capture() {}
void Input::poll_capture() {}
PadInputs Input::read_device(std::size_t) const { return {}; }
SDL_Gamepad* Input::gamepad(int) const { return nullptr; }
bool Input::take_devices_changed() { return false; }
void Input::set_bindings(const std::array<Bindings, kPadPorts>& bindings) { m_bindings = bindings; }
void Input::set_players(const Players& players) { m_players = players; }
void Input::set_ports(int count) { m_ports = std::clamp(count, 1, kPadPorts); }
void Input::set_local_players(int count) { m_local_players = std::clamp(count, 1, m_ports); }

PlayerInput Input::player_input(int port) const {
    return port == 0 ? PlayerInput::Controller : PlayerInput::None;
}

const Device* Input::controller(int port) const { 
    return port == 0 && m_pads[0].connected ? &kPad : nullptr;
}

// ---- The events ----

int run_pumped(int (*program)(void*), void* arg) { return program(arg); }
// The Switch's applet loop runs in poll_event: nothing to read without taking events.
void pump_events() {}

namespace {

// The program's event watches (SDL_AddEventWatch, platform/sdl.h). Theirs to add and remove on any
// thread; called on the main one.
struct EventWatch {
    SDL3_EventWatch call;
    void* user;
};

std::mutex g_watch_mutex;
std::vector<EventWatch> g_watches;
std::uint16_t g_watched_pad = 0xFFFF;  // The pad as poll_event last saw it, a pressed button 0.
const SDL_threadID g_main_thread = SDL_ThreadID();  // Static initialisation runs on the main thread.

// Tells the watches of an event of `type`.
void tell_watches(Uint32 type) {
    std::vector<EventWatch> watches;

    {
        const std::lock_guard lock(g_watch_mutex);
        watches = g_watches;
    }

    for (const EventWatch& watch : watches) {
        SDL_Event event{};

        event.type = type;
        watch.call(watch.user, &event);
    }
}

// Tells the watches of a press on the pad since the last call.
void watch_pad() {
    std::uint16_t buttons = 0xFFFF;
    std::uint8_t analog[4];

    switch_read_pad(0, &buttons, analog);

    if ((g_watched_pad & ~buttons & 0xFFFF) != 0) {
        tell_watches(SDL_EVENT_GAMEPAD_BUTTON_DOWN);
    }

    g_watched_pad = buttons;
}

}  // namespace

bool poll_event(SDL_Event& event) {
    // appletMainLoop runs the applet hooks (the clocks' focus watch) on this thread; the clocks'
    // minute log runs here too, so both stay on one thread.
    if (!appletMainLoop()) {
        event.type = SDL_EVENT_QUIT;
        return true;
    }

    switch_clocks::tick();

    if (switch_clocks::take_unexpected()) {
        event.type = SDL_EVENT_QUIT;
        return true;
    }

    SDL2_Event input;

    if (!SDL_PollEvent(&input)) {
        watch_pad();
        return false;
    }

    event.type = 0;

    if (input.type == SDL_QUIT) {
        event.type = SDL_EVENT_QUIT;
    }

    if (input.type == SDL_KEYDOWN) {
        event.key = SDL_KeyboardEvent{};
        event.key.type = SDL_EVENT_KEY_DOWN;
        event.key.scancode = input.key.keysym.scancode;
        event.key.key = input.key.keysym.sym;
        event.key.mod = input.key.keysym.mod;
        event.key.down = true;
        event.key.repeat = input.key.repeat != 0;
    }

    if (input.type == SDL_WINDOWEVENT) {
        switch (input.window.event) {
            case SDL_WINDOWEVENT_SIZE_CHANGED:
                event.window = {SDL_EVENT_WINDOW_RESIZED, input.window.data1, input.window.data2};
                break;
            case SDL_WINDOWEVENT_FOCUS_LOST:
                event.type = SDL_EVENT_WINDOW_FOCUS_LOST;
                break;
            case SDL_WINDOWEVENT_FOCUS_GAINED:
                event.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
                break;
            default:
                break;
        }
    }

    return true;
}

}  // namespace openrac::platform

bool SDL_AddEventWatch(SDL3_EventWatch watch, void* user) {
    const std::lock_guard lock(openrac::platform::g_watch_mutex);

    openrac::platform::g_watches.push_back({watch, user});
    return true;
}

void SDL_RemoveEventWatch(SDL3_EventWatch watch, void* user) {
    const std::lock_guard lock(openrac::platform::g_watch_mutex);

    std::erase_if(openrac::platform::g_watches, [&](const auto& one) {
        return one.call == watch && one.user == user;
    });
}

bool SDL_IsMainThread() { return SDL_ThreadID() == openrac::platform::g_main_thread; }

bool SDL_SetCurrentThreadPriority(SDL_ThreadPriority priority) {
    if (priority != SDL_THREAD_PRIORITY_TIME_CRITICAL) {
        return SDL_SetThreadPriority(priority) == 0;
    }

    // A thread starts on its creator's core and stays there, in turns with it: a new one would wait
    // for the game's tick to end. Any core of the process, the highest first (the render worker
    // takes the lowest), and one priority ahead of the others (0x2C), which it then interrupts.
    u64 allowed = 0;

    if (R_FAILED(svcGetInfo(&allowed, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0)) || allowed == 0) {
        return false;
    }

    const s32 highest = 63 - std::countl_zero(allowed);

    return R_SUCCEEDED(svcSetThreadCoreMask(CUR_THREAD_HANDLE, highest, static_cast<u32>(allowed)))
           && R_SUCCEEDED(svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2B));
}
