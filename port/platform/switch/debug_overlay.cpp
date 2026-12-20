// SPDX-License-Identifier: GPL-3.0-or-later
// Desktop inspection tools are omitted from the initial Switch renderer.
#include "game/common/debug_overlay.h"
#include "common/log.h"
namespace openrac::frontend::debug_overlay {
void request() {}
bool visible() { return false; }
bool event(const SDL_Event&) { return false; }
void tick(const Tick&) {}
void begin(bool, bool, float, std::uint64_t) {}
void before_render(renderer::Renderer*, std::uint64_t) {}
void draw(const Shown&) {}
void pad(std::uint16_t, const std::uint8_t[4]) {}
bool holding() { return false; }
double tick_stretch() { return 1.0; }
bool drawer_available() { return false; }
void toggle_drawer() {}
bool touch_editing() { return false; }
bool take_touch_reset() { return false; }
void set_touch_guides(float, float) {}
bool take_settings_changed() { return false; }
void notice(const std::string& text) { if (!text.empty()) log::warn("{}", text); }
void release() {}

// Upstream's desktop tools since: the camera debugger, free camera, picker and review shots.
CameraDebugFrame camera_debug_frame() { return {}; }
void camera_debug_event(const SDL_Event&) {}
bool free_camera_enabled() { return false; }
bool free_camera_drawn() { return false; }
void meat_proxy_review_update() {}
bool meat_proxy_review_skips_landing() { return false; }
bool meat_proxy_review_skips_flight() { return false; }
bool picker_snapshot_needed() { return false; }
void set_picker_report_folder(const std::string&) {}
void place_review_camera(int, std::array<float, 3>, std::array<float, 3>, std::optional<int>) {}
void release_review_camera() {}
void set_touch_selected(float) {}
int take_touch_size_steps() { return 0; }
// No cards on screen: the log keeps what they would say.
void notify(Notification n) {
    if (!n.title.empty()) log::info("{}{}{}", n.title, n.text.empty() ? "" : ": ", n.text);
}
void dismiss(std::string_view) {}
// The in-game menu's pages (debug/menu_items.cpp, a desktop source): none. The game's own Video
// pages take the Switch's rows instead (options_menu.cpp, platform/switch/video_page.cpp).
std::vector<menu::Id> game_page_entries() { return {}; }
std::string game_page_label(menu::Id) { return {}; }
std::string game_page_value(menu::Id) { return {}; }
void game_page_step(menu::Id, int) {}
bool option_off(menu::Id) { return false; }
void toggle_texture_pack() {}
}
