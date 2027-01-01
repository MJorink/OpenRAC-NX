// SPDX-License-Identifier: GPL-3.0-or-later
// OpenRAC-NX.nro: one launcher for every game on the Switch. It sets a game up from the player's
// disc image, holds the settings, and starts the game's own program (launcher_games.h), which the
// homebrew loader runs once this one has ended.
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <switch.h>
#include <unistd.h>

#include "assets/disc/sector_map.h"
#include "game/common/lib/card_storage.h"
#include "platform/switch/input.h"
#include "platform/switch/launcher_games.h"
#include "platform/switch/launcher_ui.h"
#include "platform/switch/overlay_stats.h"
#include "platform/switch/paths.h"
#include "polaris/features/scene/disc_cache.h"
#include "polaris/features/scene/disc_import.h"
#include "settings.h"

namespace {
using namespace openrac;
using namespace openrac::platform;
using launcher_games::Game;
using launcher_ui::Page;
using launcher_ui::Status;
using settings_rows::Row;
namespace fs = std::filesystem;
namespace paths = platform::switch_paths;

constexpr u64 kDirections = HidNpadButton_Up | HidNpadButton_Down | HidNpadButton_Left | HidNpadButton_Right;

std::unique_ptr<launcher_ui::Graphics> ui;
std::string notice;

// What the launcher knows of a game while it runs.
struct Slot {
    const Game& game;
    std::shared_ptr<const artwork::Image> icon;
    std::unique_ptr<artwork::Library> art;
    Status status = Status::ComingSoon;

    bool playable() const { return game.setup != nullptr; }
    std::string id() const { return std::string(game.setup->id); }
    fs::path program() const { return fs::path(paths::kGames) / ("openrac-" + id() + paths::kGameSuffix); }
    fs::path settings_file() const { return fs::path(paths::kSettings) / (id() + ".ini"); }
    fs::path levels() const { return fs::path(paths::kData) / "port" / game.setup->key; }
    fs::path disc_folder() const { return fs::path(paths::kData) / "iso_data" / game.setup->game; }
    fs::path cards() const { return fs::path(paths::kCards) / game.setup->serial; }
};
std::vector<Slot> slots;
int chosen = 0;       // the game selected on the home screen
int settings_of = 0;  // the game whose own settings are loaded beside the shared ones

appearance::Settings look;
std::shared_ptr<const artwork::Image> local_background;

fs::path look_file() { return fs::path(paths::kArtwork) / "appearance.ini"; }

// ---- Settings ----

void load_settings(int index) {
    if (!slots[index].playable()) return;
    settings_of = index;
    launcher_games::use_fixes(slots[index].game);
    settings::load(slots[index].settings_file());
}

// The shared file is new in v0.5: an installation from before it gets one from the first game it
// has settings of.
void open_settings() {
    const auto shared = fs::path(paths::kSettings) / "shared.ini";
    settings::set_shared_file(shared);
    std::error_code ec;
    if (!fs::exists(shared, ec) && !fs::exists(shared.string() + ".previous", ec)) {
        for (int i = 0; i < int(slots.size()); ++i) {
            if (slots[i].playable() && fs::is_regular_file(slots[i].settings_file(), ec)) {
                load_settings(i);
                settings::save();
                break;
            }
        }
    }
    load_settings(0);
}

void save_settings() {
    notice = settings::save() ? "Saved. Applied when you start a game."
                              : "Settings could not be saved. Check the SD card.";
}

// ---- Installation ----

bool signature(const fs::path& path, std::streamoff offset, const char* expected, std::size_t size) {
    std::ifstream file(path, std::ios::binary);
    char bytes[8]{};
    file.seekg(offset);
    return size <= sizeof(bytes) && file.read(bytes, std::streamsize(size)) && std::memcmp(bytes, expected, size) == 0;
}

// Whether every level the game needs is prepared, by this version's format.
bool levels_ready(const Slot& slot) {
    std::error_code ec;
    const auto root = slot.levels();
    if (fs::exists(root / "setup-in-progress", ec)) return false;
    const auto folder = [&](int level) {
        char name[16];
        std::snprintf(name, sizeof name, "level_%02d", level);
        return root / name;
    };
    const auto manifest = [&](int level) { return fs::is_regular_file(folder(level) / "manifest.json", ec); };
    const auto levels = slot.game.setup->levels;
    if (!fs::exists(root / "setup-complete", ec)) {
        // A PC's export, copied to the card.
        const auto first = levels.first(std::min<std::size_t>(2, levels.size()));
        return manifest(0) && std::all_of(first.begin(), first.end(), manifest);
    }
    std::ifstream stamp(root / "setup-complete");
    unsigned version = 0;
    if (!(stamp >> version) || version != scene::kDiscCacheVersion) return false;
    return std::all_of(levels.begin(), levels.end(), [&](int level) {
        return manifest(level) && (fs::is_regular_file(folder(level) / "scene.orcache", ec)
                                   || fs::is_regular_file(folder(level) / "placements.json", ec));
    });
}

// The game's disc image: the one it was prepared from, else the one in /switch/openrac/ whose boot
// files are the game's, whatever its name.
fs::path disc_image(const Slot& slot) {
    std::error_code ec;
    const auto installed = assets::disc::installed_image(slot.disc_folder());
    if (fs::is_regular_file(installed, ec)) return installed;
    for (fs::directory_iterator it(paths::kHome, ec), end; !ec && it != end; it.increment(ec)) {
        auto extension = it->path().extension().string();
        for (auto& c : extension) c = char(std::tolower(static_cast<unsigned char>(c)));
        std::error_code file;
        if (extension == ".iso" && it->is_regular_file(file) && scene::is_switch_disc(*slot.game.setup, it->path())) {
            return it->path();
        }
    }
    return {};
}

void inspect(Slot& slot) {
    std::error_code ec;
    if (!slot.playable()) {
        slot.status = Status::ComingSoon;
    } else if (!fs::is_regular_file(slot.program(), ec)) {
        slot.status = Status::NoProgram;
    } else if (signature(assets::disc::installed_image(slot.disc_folder()), 16 * 2048, "\1CD001\1", 7)
               && signature(slot.disc_folder() / slot.game.setup->serial, 0, "\177ELF", 4) && levels_ready(slot)) {
        slot.status = Status::Ready;
    } else {
        slot.status = disc_image(slot).empty() ? Status::NoDisc : Status::Unprepared;
    }
}

const char* status_text(Status status) {
    switch (status) {
        case Status::Ready: return "Ready to play";
        case Status::Unprepared: return "Needs preparing";
        case Status::NoDisc: return "Disc image not found";
        case Status::NoProgram: return "Game program missing";
        case Status::ComingSoon: break;
    }
    return "Coming soon";
}

// What to do about a game that cannot be prepared or played.
std::string advice(const Slot& slot) {
    if (slot.status == Status::NoProgram) {
        return "Copy " + slot.program().filename().string() + " from the release to /switch/openrac/games/.";
    }
    if (slot.status == Status::NoDisc) {
        return "Copy your " + std::string(slot.game.setup->region) + " ISO (" + std::string(slot.game.setup->serial)
               + ") to /switch/openrac/.";
    }
    return std::string(slot.game.title) + " is coming soon.";
}

// Writes a file in the game's save folder and reads it back.
bool check_card(const Slot& slot) {
    const auto root = slot.cards().string();
    if (!card_directory(root.c_str())) return false;
    const auto path = root + "/.openrac-write-test";
    const char marker[] = "OpenRAC save storage check";
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(marker, 1, sizeof marker, f) == sizeof marker;
    if (std::fflush(f) != 0 || fsync(fileno(f)) != 0) ok = false;
    if (std::fclose(f) != 0) ok = false;
    f = std::fopen(path.c_str(), "rb");
    if (f) {
        char readback[sizeof marker]{};
        ok = ok && std::fread(readback, 1, sizeof readback, f) == sizeof readback
             && std::memcmp(marker, readback, sizeof marker) == 0;
        std::fclose(f);
    } else {
        ok = false;
    }
    std::remove(path.c_str());
    return ok;
}

// Prepares a game's data from its disc, or checks what is there and makes what is missing again.
void prepare(PadState& pad, Slot& slot) {
    std::string step;
    std::ofstream log;
    try {
        if (appletGetAppletType() != AppletType_Application && appletGetAppletType() != AppletType_SystemApplication) {
            notice = "Preparing needs full application mode: hold R while you open a game, then start OpenRAC-NX.";
            return;
        }
        const auto image = disc_image(slot);
        if (image.empty()) {
            slot.status = Status::NoDisc;
            notice = advice(slot);
            return;
        }
        if (card_directory(paths::kData)) log.open(fs::path(paths::kData) / "setup.log", std::ios::trunc);
        const std::string title(slot.game.title);
        auto drawn = std::chrono::steady_clock::time_point{};
        std::string last;
        scene::prepare_switch_disc(*slot.game.setup, image, paths::kData, [&](const std::string& text, unsigned done, unsigned total) {
            step = text;
            if (!appletMainLoop()) return false;
            padUpdate(&pad);
            if (padGetButtonsDown(&pad) & HidNpadButton_Plus) return false;
            const auto now = std::chrono::steady_clock::now();
            if (text != last || now - drawn > std::chrono::milliseconds(250)) {
                if (text != last) {
                    log << done << '/' << total << ' ' << text << '\n';
                    log.flush();
                }
                std::string error;
                if (!ui->progress(title, text, done, total, error)) throw std::runtime_error(error);
                drawn = now;
                last = text;
            }
            return true;
        });
        inspect(slot);
        notice = slot.status == Status::Ready ? title + " is ready to play." : advice(slot);
        return;
    } catch (const std::exception& e) {
        notice = step.empty() ? e.what() : step + ": " + e.what();
        log << "ERROR: " << notice << '\n';
    }
    inspect(slot);
}

// The loader starts the game's program when this one ends.
bool start(Slot& slot) {
    inspect(slot);
    if (slot.status != Status::Ready) {
        notice = "The game's files changed: " + std::string(status_text(slot.status)) + ".";
        return false;
    }
    if (!check_card(slot)) {
        notice = "Cannot write to the save folder. Check the SD card.";
        return false;
    }
    const std::string program = slot.program().string();
    const std::string arguments = program + " --data " + paths::kData + " --window --no-mods";
    if (!envHasNextLoad() || R_FAILED(envSetNextLoad(program.c_str(), arguments.c_str()))) {
        notice = "This homebrew loader cannot start another program. Open OpenRAC-NX from Homebrew Menu.";
        return false;
    }
    return true;
}

// ---- Rows ----

struct Item {
    launcher_ui::Row row;
    // Left (-1), Right (1), or A (1, `confirm`).
    std::function<void(int by, bool confirm)> act;
    int binding = -1;  // the controller action it binds
};

Item heading(const char* label) { return {{label, "", "", true, false}, {}}; }

Item setting(Row row) {
    return {{settings_rows::label(row), settings_rows::value(row), settings_rows::help(row)},
            [row](int by, bool) { settings_rows::step(row, by); save_settings(); }};
}

bool ask_text(const char* title, const char* guide, const std::string& initial, bool secret, std::string& out) {
    SwkbdConfig keyboard{};
    if (R_FAILED(swkbdCreate(&keyboard, 0))) { notice = "Could not open the keyboard."; return false; }
    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetHeaderText(&keyboard, title);
    swkbdConfigSetGuideText(&keyboard, guide);
    swkbdConfigSetStringLenMax(&keyboard, secret ? 128 : 100);
    swkbdConfigSetPasswordFlag(&keyboard, secret ? 1 : 0);
    swkbdConfigSetInitialText(&keyboard, initial.c_str());
    char text[512]{};
    const Result result = swkbdShow(&keyboard, text, sizeof(text));
    swkbdClose(&keyboard);
    if (R_FAILED(result)) return false;
    out = text;
    return true;
}

void capture_binding(PadState& pad, int action) {
    controller::BindingCapture capture;
    std::string prompt = "Release all buttons, then press the new button.", shown;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (appletMainLoop() && std::chrono::steady_clock::now() < end) {
        padUpdate(&pad);
        const auto raw = padGetButtons(&pad);
        constexpr u64 cancel = HidNpadButton_Plus | HidNpadButton_Minus;
        HidTouchScreenState touch{};
        const bool touched = hidGetTouchScreenStates(&touch, 1) > 0 && touch.count
                             && launcher_ui::kCancel.holds(int(touch.touches[0].x), int(touch.touches[0].y));
        const auto state = capture.update(switch_physical_buttons(raw));
        if ((raw & cancel) == cancel || touched || state == controller::CaptureState::Cancelled) {
            notice = "Rebind cancelled. Existing binding kept.";
            return;
        }
        switch (state) {
            case controller::CaptureState::Cancelled: break;
            case controller::CaptureState::ReleaseButtons: prompt = "Release all buttons, then press the new button."; break;
            case controller::CaptureState::PressButton: prompt = "Press one controller button, then release it."; break;
            case controller::CaptureState::MultipleButtons: prompt = "Use one button at a time. Release and try again."; break;
            case controller::CaptureState::ReleaseToConfirm:
                prompt = std::string("Release ") + controller::binding_name(capture.physical) + " to confirm.";
                break;
            case controller::CaptureState::Bound:
                controller::bind(settings::get().controller, unsigned(action), capture.physical);
                notice = settings::save() ? std::string("Bound ") + controller::kActionNames[action] + " to "
                                                + controller::binding_name(capture.physical) + ". Occupied bindings are swapped."
                                          : "Binding changed, but settings could not be saved.";
                return;
        }
        if (shown != prompt) {
            std::string error;
            if (!ui->binding(controller::kActionNames[action], prompt, error)) { notice = error; return; }
            shown = prompt;
        }
        svcSleepThread(16'000'000);
    }
    notice = "Rebind timed out. Existing binding kept.";
}

std::vector<Item> controller_items(PadState& pad) {
    auto& c = settings::get().controller;
    std::vector<Item> items;
    const auto number = [&](const char* label, int& field, int step, int low, int high, const char* help) {
        items.push_back({{label, std::to_string(field) + "%", help}, [&field, step, low, high](int by, bool) {
            field = std::clamp(field + by * step, low, high);
            save_settings();
        }});
    };
    const auto toggle = [&](const char* label, bool& field) {
        items.push_back({{label, field ? "On" : "Off", ""}, [&field](int, bool) { field = !field; save_settings(); }});
    };
    number("Movement deadzone", c.movement_deadzone, 1, 0, 30, "How far the stick moves before it counts.");
    number("Camera deadzone", c.camera_deadzone, 1, 0, 30, "How far the stick moves before it counts.");
    number("Camera horizontal speed", c.camera_x, 5, 25, 200, "How fast the camera turns.");
    number("Camera vertical speed", c.camera_y, 5, 25, 200, "How fast the camera turns.");
    toggle("Invert camera X", c.invert_x);
    toggle("Invert camera Y", c.invert_y);
    toggle("Swap sticks", c.swap_sticks);
    for (int action = 0; action < 16; ++action) {
        items.push_back({{controller::kActionNames[action], controller::binding_name(c.buttons[action]),
                          "A: press a new button for this action. X clears it. Left / Right cycles through buttons."},
            [&pad, &c, action](int by, bool confirm) {
                if (confirm) { capture_binding(pad, action); return; }
                controller::bind(c, unsigned(action), (c.buttons[action] + 1 + by + 17) % 17 - 1);
                save_settings();
            }, action});
    }
    items.push_back({{"Restore controller defaults", "Restore", "Every controller setting back to its default.", false, true},
        [&c](int, bool confirm) { if (confirm) { c = controller::Profile{}; save_settings(); } }});
    return items;
}

std::vector<Item> game_items(PadState& pad, Slot& slot) {
    std::vector<Item> items;
    if (!slot.game.rows.empty()) {
        items.push_back(heading("GAME"));
        for (const Row row : slot.game.rows) items.push_back(setting(row));
    }
    if (fixes::count() > 0) {
        items.push_back(heading("GAME FIXES"));
        for (int i = 0; i < fixes::count(); ++i) {
            items.push_back({{fixes::fix(i).name, fixes::on(i) ? "On" : "Off",
                              "On is the port's fix. Off restores the console's original behaviour."},
                [i](int, bool) { fixes::set(i, !fixes::on(i)); save_settings(); }});
        }
    }
    items.push_back(heading("GAME DATA"));
    items.push_back({{"Prepare again", status_text(slot.status),
                      "Checks the disc image and every prepared level, and makes what is missing or damaged again. "
                      "Saves and settings are kept.", false, true},
        [&pad, &slot](int, bool confirm) { if (confirm) prepare(pad, slot); }});
    return items;
}

bool load_local_background() {
    std::string error;
    for (const char* name : {"background.png", "background.jpg"}) {
        if (auto image = artwork::load_image(fs::path(paths::kArtwork) / name, error)) {
            local_background = std::move(image);
            return true;
        }
    }
    return false;
}

void save_look() {
    notice = appearance::save(look_file(), look) ? "Appearance saved." : "Appearance could not be saved. Check the SD card.";
}

std::vector<Item> appearance_items() {
    using appearance::Background;
    using appearance::Color;
    constexpr const char* kNoBackground = "Add background.png or background.jpg to /switch/openrac/artwork/; it was not found.";
    const auto p = look.palette();
    std::vector<Item> items;
    items.push_back({{"Theme", look.preset == appearance::Preset::Dark ? "Dark" : look.preset == appearance::Preset::Light ? "Light" : "Custom",
                      "Editing a colour below makes the theme Custom."},
        [](int by, bool) { look.select(appearance::Preset((int(look.preset) + by + 3) % 3)); save_look(); }});
    const std::pair<const char*, Color> colours[] = {{"Background colour", p.background}, {"Bar colour", p.sidebar},
        {"Panel colour", p.panel}, {"Text colour", p.text}, {"Secondary text colour", p.muted},
        {"Accent colour", p.accent}, {"Border colour", p.border}};
    for (int i = 0; i < 7; ++i) {
        items.push_back({{colours[i].first, appearance::hex(colours[i].second), "A: type a colour as #RRGGBB. Left / Right tries others."},
            [i, colour = colours[i].second](int by, bool confirm) mutable {
                if (confirm) {
                    std::string text;
                    if (!ask_text("Choose colour (#RRGGBB)", "#RRGGBB", appearance::hex(colour), false, text)) return;
                    if (!appearance::parse_color(text, colour)) { notice = "That is not a colour. Use six hex digits, for example #44E8C1."; return; }
                } else {
                    using appearance::rgb;
                    constexpr Color choices[] = {rgb(9,17,30), rgb(255,255,255), rgb(236,244,249), rgb(19,32,49), rgb(144,166,184),
                        rgb(68,232,193), rgb(0,111,98), rgb(64,132,242), rgb(157,97,231), rgb(237,96,140), rgb(234,82,65), rgb(255,177,87)};
                    const int count = int(std::size(choices));
                    const int now = int(std::find(std::begin(choices), std::end(choices), colour) - choices) % count;
                    colour = choices[(now + by + count) % count];
                }
                look.color(i, colour);
                save_look();
            }});
    }
    items.push_back({{"Behind the games", look.background == Background::Solid ? "Plain colour"
                          : look.background == Background::SelectedArtwork ? "The game's artwork" : "Your own picture",
                      "What the home screen shows behind the games. A game's artwork is chosen on the Artwork page; your own "
                      "picture is background.png or background.jpg in /switch/openrac/artwork/."},
        [](int by, bool) {
            look.background = Background((int(look.background) + by + 3) % 3);
            save_look();
            if (look.background == Background::LocalImage && !load_local_background()) notice = kNoBackground;
        }});
    items.push_back({{"Picture dimming", std::to_string(look.tint) + "%", "How much the picture behind the games is dimmed."},
        [](int by, bool) { look.tint = std::clamp(look.tint + by * 5, 0, 90); save_look(); }});
    items.push_back({{"Reload your own picture", "Load", "Reads background.png or background.jpg again.", false, true},
        [](int, bool confirm) {
            if (!confirm) return;
            if (!load_local_background()) { notice = kNoBackground; return; }
            look.background = Background::LocalImage;
            save_look();
        }});
    items.push_back({{"Restore appearance defaults", "Restore", "The dark theme and the game's artwork. Pictures and the API key are kept.", false, true},
        [](int, bool confirm) { if (confirm) { look = {}; save_look(); } }});
    return items;
}

std::vector<Item> artwork_items(Slot& slot) {
    auto& art = *slot.art;
    const auto s = art.state();
    const std::string kept = "Your art stays cached offline. The key stays on your SD card.";
    std::vector<Item> items;
    const auto action = [&](const char* label, const std::string& value, const std::string& help, std::function<void()> run) {
        items.push_back({{label, value, help, false, true}, [run = std::move(run)](int, bool confirm) { if (confirm) run(); }});
    };
    action("SteamGridDB API key", s.key_set ? "Saved" : "Add", "Your personal key, used for every game. " + kept, [&art] {
        std::string text;
        if (!ask_text("SteamGridDB API key", "Your personal SteamGridDB API key", "", true, text)) return;
        art.set_key(text);
        for (auto& other : slots) if (other.art && other.art.get() != &art) other.art->reread_key();
    });
    action("Search game", s.query, "", [&art, query = s.query] {
        std::string text;
        if (ask_text("Find game artwork", "The game's name", query, false, text)) art.search(text);
    });
    items.push_back({{"Game", s.games.empty() ? "Search first" : s.games[s.game].name, ""}, [&art](int by, bool) { art.select_game(by); }});
    action("Find artwork", s.busy ? "Working..." : "Search", "", [&art] { art.browse(); });
    items.push_back({{"Choice", s.images.empty() ? "Find artwork first"
                          : std::to_string(s.image + 1) + " / " + std::to_string(s.images.size()) + "  " + s.images[s.image].author, ""},
        [&art](int by, bool) { art.select_image(by); }});
    action("Download and apply", s.busy ? "B to cancel" : "Download", kept, [&art] { art.download(); });
    action("Load local artwork", "custom.png / custom.jpg", "From this game's folder in /switch/openrac/artwork/.", [&art] { art.reload_local(); });
    action("No artwork", "Remove", "A plain background behind this game.", [&art] { art.reset(); });
    for (auto& item : items) if (item.row.help.empty()) item.row.help = kept;
    return items;
}

std::vector<Item> page_items(Page page, PadState& pad) {
    std::vector<Item> items;
    const auto list = [&](std::initializer_list<Row> rows) { for (const Row row : rows) items.push_back(setting(row)); };
    switch (page) {
        case Page::Display:
            list({Row::Aspect, Row::Hud, Row::Resolution, Row::HandheldResolution, Row::DockedResolution, Row::Msaa,
                  Row::TextureFilter, Row::Anisotropy, Row::DrawDistance, Row::VSync, Row::FrameRate, Row::FrameCap,
                  Row::FrameCounter});
            break;
        case Page::Audio: list({Row::MasterVolume, Row::MusicVolume, Row::SoundVolume, Row::Playback}); break;
        case Page::Gameplay: list({Row::SkipCutscenes, Row::VerboseLog}); break;
        case Page::Controller: return controller_items(pad);
        case Page::Game: return game_items(pad, slots[settings_of]);
        case Page::Artwork: return artwork_items(slots[settings_of]);
        case Page::Appearance: return appearance_items();
        default: break;
    }
    return items;
}

std::vector<launcher_ui::MenuEntry> menu_entries() {
    std::vector<launcher_ui::MenuEntry> entries = {{Page::Display, -1, "Display", "SETTINGS FOR ALL GAMES"},
        {Page::Audio, -1, "Audio"}, {Page::Gameplay, -1, "Gameplay"}, {Page::Controller, -1, "Controller"}};
    const char* section = "SETTINGS FOR ONE GAME";
    for (int i = 0; i < int(slots.size()); ++i) {
        if (!slots[i].playable()) continue;
        entries.push_back({Page::Game, i, std::string(slots[i].game.title), section});
        section = nullptr;
    }
    entries.push_back({Page::Saves, -1, "Saves", "LAUNCHER"});
    entries.push_back({Page::Artwork, -1, "Artwork"});
    entries.push_back({Page::Appearance, -1, "Appearance"});
    entries.push_back({Page::About, -1, "About"});
    return entries;
}

u64 button_of(launcher_ui::Key key) {
    switch (key) {
        case launcher_ui::Key::A: return HidNpadButton_A;
        case launcher_ui::Key::B: return HidNpadButton_B;
        case launcher_ui::Key::X: return HidNpadButton_X;
        case launcher_ui::Key::Y: return HidNpadButton_Y;
        case launcher_ui::Key::LR: return HidNpadButton_R;
        case launcher_ui::Key::Plus: return HidNpadButton_Plus;
        case launcher_ui::Key::LeftRight:
        case launcher_ui::Key::UpDown: break;
    }
    return 0;
}

class Launcher {
    PadState pad{};
    const std::vector<launcher_ui::MenuEntry> entries = menu_entries();
    Page page = Page::Home;
    bool menu = false;
    int entry = 0;       // the side bar's line
    int page_entry = 0;  // the one the open page was opened from
    int selected = 0;
    std::vector<Item> items;
    std::vector<launcher_ui::SaveCard> saves;

    // Touch: where it began, and what it does when it ends there.
    bool touching = false, moved = false;
    int touch_x = 0, touch_y = 0, swipe_y = 0;
    u64 touch_button = 0;
    u64 held_direction = 0;
    std::chrono::steady_clock::time_point repeat_at{};

    void refresh_items() {
        items = page_items(page, pad);
        if (items.empty()) { selected = 0; return; }
        selected = std::clamp(selected, 0, int(items.size()) - 1);
        while (items[selected].row.heading && selected + 1 < int(items.size())) ++selected;
    }

    void move(int by) {
        const int n = int(items.size());
        if (n == 0) return;
        do selected = (selected + by + n) % n; while (items[selected].row.heading);
    }

    void check_saves() {
        saves.clear();
        for (const auto& slot : slots) {
            if (!slot.playable()) continue;
            launcher_ui::SaveCard card{std::string(slot.game.title),
                "/switch/openrac/memcard/" + std::string(slot.game.setup->serial) + "/", 0, check_card(slot)};
            std::error_code ec;
            for (fs::recursive_directory_iterator it(slot.cards(), ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code file;
                card.files += it->is_regular_file(file);
            }
            saves.push_back(std::move(card));
        }
    }

    void open(int index) {
        entry = page_entry = index;
        page = entries[index].page;
        menu = false;
        selected = 0;
        notice.clear();
        // The page of a game, or the artwork of the one selected on the home screen.
        if (page == Page::Game) load_settings(entries[index].game);
        else if (slots[chosen].playable()) load_settings(chosen);
        if (page == Page::Saves) check_saves();
    }

    // The next playable game's page, from a page that is one game's.
    void other_game(int by) {
        const int n = int(slots.size());
        int next = settings_of;
        do next = (next + by + n) % n; while (!slots[next].playable());
        load_settings(next);
        selected = 0;
        notice.clear();
        for (int i = 0; page == Page::Game && i < int(entries.size()); ++i) {
            if (entries[i].page == Page::Game && entries[i].game == next) entry = page_entry = i;
        }
    }

    bool draw() {
        launcher_ui::View v;
        v.page = page;
        v.menu = menu;
        v.entries = entries;
        v.entry = entry;
        v.game = chosen;
        v.selected = selected;
        v.notice = notice;
        v.appearance = look;
        for (const auto& slot : slots) {
            v.games.push_back({std::string(slot.game.title), status_text(slot.status), slot.status, slot.icon});
        }
        if (page == Page::Home) {
            if (look.background == appearance::Background::LocalImage) v.background = local_background;
            if (look.background == appearance::Background::SelectedArtwork && slots[chosen].art) {
                const auto art = slots[chosen].art->state();
                if (art.custom) v.background = art.art;
            }
        } else {
            const bool one = page == Page::Game || page == Page::Artwork;
            const std::string game(slots[settings_of].game.title);
            v.title = page == Page::Game ? game : entries[page_entry].label;
            v.scope = page == Page::Game ? "This game only" : one ? game
                      : page == Page::Saves || page == Page::Appearance || page == Page::About ? "" : "All games";
            for (const auto& item : items) v.rows.push_back(item.row);
            v.saves = saves;
            if (page == Page::Artwork) {
                const auto art = slots[settings_of].art->state();
                v.preview = art.art;
                if (notice.empty()) v.notice = art.message;
            }
        }
        std::string error;
        if (ui->show(v, error)) return true;
        std::fprintf(stderr, "launcher: %s\n", error.c_str());
        return false;
    }

    // What a touch that begins at x, y selects, and the button it is when it ends there.
    u64 touch_down(int x, int y) {
        namespace l = launcher_ui;
        if (const auto hint = ui->hint_at(x, y)) return button_of(*hint);
        if (menu) {
            for (int i = 0; i < int(entries.size()); ++i) {
                if (l::menu_box(entries, i).holds(x, y)) { entry = i; return HidNpadButton_A; }
            }
            return x >= l::kMenuW && y < l::kFooterY ? u64(HidNpadButton_B) : 0;
        }
        if (page == Page::Home) {
            const int count = int(slots.size());
            for (int i = 0; i < count; ++i) {
                if (!l::card_box(i, count, chosen).holds(x, y)) continue;
                if (i == chosen) return HidNpadButton_A;
                chosen = i;
                notice.clear();
                return 0;
            }
            return 0;
        }
        if (x >= l::kRowX && x < l::kRowX + l::kRowW && y >= l::kRowY && y < l::kRowY + l::kVisibleRows * l::kRowStep) {
            const int row = l::first_visible_row(selected) + (y - l::kRowY) / l::kRowStep;
            if (row < int(items.size()) && !items[row].row.heading) {
                selected = row;
                return x >= l::kRowValueX ? u64(HidNpadButton_A) : 0;
            }
        }
        return 0;
    }

    // The buttons of this turn: pressed, repeated by holding a direction, or touched.
    u64 buttons(bool& touched) {
        padUpdate(&pad);
        u64 b = padGetButtonsDown(&pad) & ~kDirections;
        u64 direction = padGetButtons(&pad) & kDirections;
        const auto stick = padGetStickPos(&pad, 0);
        if (std::abs(stick.y) > std::abs(stick.x) && std::abs(stick.y) > 16000) {
            direction |= stick.y > 0 ? HidNpadButton_Up : HidNpadButton_Down;
        } else if (std::abs(stick.x) > 16000) {
            direction |= stick.x > 0 ? HidNpadButton_Right : HidNpadButton_Left;
        }
        const auto now = std::chrono::steady_clock::now();
        if (direction != held_direction) {
            b |= direction & ~held_direction;
            repeat_at = now + std::chrono::milliseconds(350);
        } else if (direction && now >= repeat_at && (menu || page != Page::Home)) {
            // Not on the home screen: a held stick would run through the games.
            b |= direction;
            repeat_at = now + std::chrono::milliseconds(90);
        }
        held_direction = direction;

        HidTouchScreenState touch{};
        if (hidGetTouchScreenStates(&touch, 1) > 0 && touch.count > 0) {
            const int x = int(touch.touches[0].x), y = int(touch.touches[0].y);
            if (!touching) {
                touching = touched = true;
                moved = false;
                touch_x = x;
                touch_y = swipe_y = y;
                touch_button = touch_down(x, y);
            } else {
                if (std::abs(x - touch_x) + std::abs(y - touch_y) > 12) moved = true;
                if (!menu && !items.empty() && std::abs(y - swipe_y) >= 32 && touch_x < launcher_ui::kHelpX
                    && touch_y < launcher_ui::kFooterY) {
                    // A list does not wrap under a finger.
                    const int before = selected, by = y < swipe_y ? 1 : -1;
                    move(by);
                    if ((selected - before) * by < 0) selected = before;
                    swipe_y = y;
                    touched = true;
                }
            }
        } else if (touching) {
            touching = false;
            if (!moved) b |= touch_button;
        }
        return b;
    }

    enum class Turn { Stay, Exit };

    Turn home(u64 b) {
        const int n = int(slots.size());
        const int by = (b & (HidNpadButton_R | HidNpadButton_Right)) ? 1 : (b & (HidNpadButton_L | HidNpadButton_Left)) ? -1 : 0;
        if (by) {
            chosen = (chosen + by + n) % n;
            notice.clear();
        }
        if (b & HidNpadButton_Y) {
            menu = true;
            notice.clear();
        } else if (!by && (b & HidNpadButton_A)) {
            auto& slot = slots[chosen];
            // Files may have been copied since the last look.
            if (slot.status != Status::Ready) inspect(slot);
            if (slot.status == Status::Ready) return start(slot) ? Turn::Exit : Turn::Stay;
            if (slot.status == Status::Unprepared) prepare(pad, slot);
            else notice = advice(slot);
        }
        return Turn::Stay;
    }

    void side_bar(u64 b) {
        const int n = int(entries.size());
        if (b & HidNpadButton_Up) entry = (entry + n - 1) % n;
        if (b & HidNpadButton_Down) entry = (entry + 1) % n;
        if (b & (HidNpadButton_B | HidNpadButton_Y)) menu = false;
        else if (b & HidNpadButton_A) open(entry);
    }

    void on_page(u64 b) {
        const bool one = page == Page::Game || page == Page::Artwork;
        if (b & HidNpadButton_B) {
            if (page == Page::Artwork && slots[settings_of].art->state().busy) {
                slots[settings_of].art->cancel();
                return;
            }
            // Back to the side bar it was opened from, over the games.
            page = Page::Home;
            menu = true;
            notice.clear();
            return;
        }
        if (b & HidNpadButton_Y) { menu = true; entry = page_entry; return; }
        if (one && (b & (HidNpadButton_L | HidNpadButton_R))) { other_game((b & HidNpadButton_R) ? 1 : -1); return; }
        if (page == Page::Saves && (b & HidNpadButton_X)) { check_saves(); notice = "Save storage checked."; }
        if (items.empty()) return;
        if (b & HidNpadButton_Up) move(-1);
        else if (b & HidNpadButton_Down) move(1);
        else if ((b & HidNpadButton_X) && items[selected].binding >= 0) {
            controller::bind(settings::get().controller, unsigned(items[selected].binding), -1);
            save_settings();
        } else if ((b & (HidNpadButton_A | HidNpadButton_Left | HidNpadButton_Right)) && items[selected].act) {
            // A copy: the action may draw this list again.
            const auto act = items[selected].act;
            act((b & HidNpadButton_Left) ? -1 : 1, (b & HidNpadButton_A) != 0);
        }
    }

public:
    // Until the player leaves, or a game is to start.
    void run() {
        padConfigureInput(1, HidNpadStyleSet_NpadStandard);
        padInitializeDefault(&pad);
        hidInitializeTouchScreen();
        bool dirty = true;
        std::uint64_t artwork_revision = 0;
        auto focus = appletGetFocusState();
        std::string shown_notice;
        auto notice_since = std::chrono::steady_clock::now();
        while (appletMainLoop()) {
            std::uint64_t revision = 0;
            for (const auto& slot : slots) if (slot.art) revision += slot.art->state().revision;
            if (revision != artwork_revision) { artwork_revision = revision; dirty = true; }
            if (appletGetFocusState() != focus) { focus = appletGetFocusState(); dirty = true; }
            // A notice stays for a few seconds, then the button hints return.
            const auto now = std::chrono::steady_clock::now();
            if (notice != shown_notice) {
                shown_notice = notice;
                notice_since = now;
            } else if (!notice.empty() && now - notice_since > std::chrono::seconds(6)) {
                notice.clear();
                shown_notice.clear();
                dirty = true;
            }
            const u64 b = buttons(dirty);
            if (b & HidNpadButton_Plus) return;
            if (b) {
                dirty = true;
                if (menu) side_bar(b);
                else if (page != Page::Home) on_page(b);
                else if (home(b) == Turn::Exit) return;
            }
            if (dirty) {
                refresh_items();
                if (!draw()) return;
                dirty = false;
            }
            svcSleepThread(16'000'000);
        }
    }
};

void show_error(const std::string& error) {
    ErrorApplicationConfig dialog;
    if (R_SUCCEEDED(errorApplicationCreate(&dialog, "OpenRAC-NX could not open its launcher.", error.c_str()))) {
        errorApplicationShow(&dialog);
    }
}
}  // namespace

int main() {
    // Before any worker thread starts.
    overlay_stats::initialize();
    std::string error;
    for (const Game& game : launcher_games::games()) {
        Slot slot{game, artwork::decode(game.icon, error), nullptr};
        if (slot.playable()) {
            // The first game's artwork stays where earlier versions kept it.
            const fs::path folder = paths::kArtwork;
            slot.art = std::make_unique<artwork::Library>(slot.id() == "rac1-pal" ? folder : folder / slot.id(), folder,
                                                          std::string(game.artwork_query), slot.icon);
        }
        inspect(slot);
        slots.push_back(std::move(slot));
    }
    look = appearance::load(look_file());
    if (look.background == appearance::Background::LocalImage) load_local_background();
    open_settings();

    ui = std::make_unique<launcher_ui::Graphics>();
    if (ui->open(error)) {
        Launcher().run();
    } else {
        show_error(error);
    }
    // The GPU, the font service and any download are let go before the loader starts what is next.
    ui.reset();
    slots.clear();
    overlay_stats::shutdown();
    return 0;
}
