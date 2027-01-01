// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The whole engine and its output on real threads for two seconds: a device that asks on a thread of its
// own and is lost on the way, the mixer, the worker, the voice chat, and a game that plays a scene and every
// other kind of sound, changes the output, and looks at everything that is told to it. What it is for is the thread sanitizer; without one it checks that they come through.

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "common/joining_thread.h"
#include "taunter/api/effects.h"
#include "taunter/control/playing_engine.h"
#include "taunter/library/ui_sounds.h"
#include "taunter/mix/master.h"
#include "taunter/output/output.h"
#include "taunter/streams/scene_sync.h"
#include "tests/check.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/made_up_sounds.h"

using namespace openrac;
using namespace openrac::taunter;
using test::sounds::BankSound;
using test::sounds::Lasts;

namespace {

// Asks for 5 ms every 5 ms, on its own thread, and says truly where it is.
class ThreadedDevice final : public Device {
public:
    ~ThreadedDevice() override { close(); }

    // It has eight loudspeakers.
    Result<DeviceInfo> open(const DeviceRequest& request, FrameSource& source) override {
        close();
        m_channels = request.channels;
        lost_now = false;
        m_stop = false;
        ++opened;
        m_thread.emplace([this, &source] { run(source); });

        return DeviceInfo{"threaded", kFrames, kFrames, 48'000, m_channels};
    }

    void close() override {
        m_stop = true;
        // Waits for it.
        m_thread.reset();
    }

    [[nodiscard]] bool lost() const noexcept override { return lost_now; }

    [[nodiscard]] DevicePosition position() const noexcept override { return m_position.get(); }

    [[nodiscard]] std::vector<std::string> names() override { return {"threaded"}; }

    std::atomic<bool> lost_now{false};   // What it says.
    std::atomic<int> opened{0};          // How often it was opened.
    std::atomic<std::int64_t> asked{0};  // The frames it has taken.

private:
    static constexpr std::int64_t kFrames = 240;

    // The thread.
    void run(FrameSource& source) {
        std::vector<float> out(static_cast<std::size_t>(kFrames) * m_channels);
        std::int64_t handed = 0;
        auto due = std::chrono::steady_clock::now();

        // Until it is closed.
        while (!m_stop) {
            source.take(out, m_channels);
            handed += kFrames;
            asked += kFrames;
            m_position.put(
                {handed - kFrames,
                 std::chrono::duration_cast<std::chrono::nanoseconds>(due.time_since_epoch())
                     .count(),
                 Trust::Reported}
            );
            due += std::chrono::milliseconds(5);
            std::this_thread::sleep_until(due);
        }
    }

    std::atomic<bool> m_stop{false};        // It is to end.
    std::size_t m_channels = 2;             // The samples of a frame. Set before its thread begins.
    PositionSlot m_position;                // What it says.
    std::optional<JoiningThread> m_thread;  // Its thread, while it is open.
};

// The voice chat's own thread: two players who walk around, one of them cut now and then.
void chat(ChatSound& sound, const std::atomic<bool>& stop) {
    const std::vector<float> said(kChatPart, 0.05f);

    for (int turn = 0; !stop; ++turn) {
        const float side = static_cast<float>(turn % 20) - 10.0f;

        for (std::size_t voice = 0; voice < 2; ++voice) {
            while (sound.wanted(voice) > 0
                   && sound.push(
                       voice,
                       {.samples = said,
                        .place = {.placed = true, .direction = {side, 1.0f, 3.0f}},
                        .volume = 1.0f}
                   )) {
            }
        }

        if (turn % 7 == 0) {
            sound.cut(1);
        }

        sound.set_volume(turn % 2 == 0 ? 1.0f : 0.8f);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

// The effects, which come and go, a mod's among them: one is made while the mixer runs. `far` is somewhere else in every
// tick.
void try_the_effects(PlayingEngine& engine, int mod, int tick) {
    static std::uint32_t placed = 0;
    const float far = static_cast<float>(tick);
    const SoundSpot spot{.placed = true, .direction = {far, 0.0f, 10.0f}};

    engine.apply({.effects_on = static_cast<std::uint32_t>(tick) * 37u % (1u << effect_count())});
    engine.set_world({.underwater = tick % 20 < 10, .stun = 0.5f, .closed = 1.0f, .size = far});
    engine.ask_places([](std::int32_t, SoundPlace& place) {
        place = {.direction = {60.0f, 0.0f, 0.0f}, .walls = 1.0f, .blast = 1.0f};
        return true;
    });

    if (tick % 15 == 0) {
        engine.mods().stop(placed);
        placed = engine.mods().play_at(mod, {.loop = true}, spot, 0.5f);
        (void)engine.mods().set_effect(placed, 1 + tick / 15 % 5, 1.0f);
    }

    (void)engine.mods().place(placed, spot, 0.4f);
}

// Everything else a game's tick may ask for: a bank sound with a place, a mod's, the menu's, a movie's; and the player
// who tries the outputs one after the other.
void play_the_rest(PlayingEngine& engine, OutputCore& core, std::uint32_t bank, int tick) {
    static const int mod = engine.mods().add(std::vector<std::int16_t>(4'800, 900), 1, 48'000);
    static std::uint32_t looped = 0;
    const std::vector<std::int16_t> movie(960 * 2, 700);
    const float far = static_cast<float>(tick);
    const std::array<SoundPlace, 1> places{SoundPlace{
        .handle = engine.sounds().play(bank, 0, {.volume = 0x100, .pan = tick * 7 % 360}),
        .direction = {far, -far, 2.0f}
    }};

    engine.place_sounds(places);
    core.set_layout(static_cast<Layout>(tick / 10 % 4));

    if (tick % 5 == 0) {
        engine.mods().stop(looped);
        looped = engine.mods().play(mod, 0.5f, 1.0f, true);
        audio::ui_sounds::play(audio::ui_sounds::Sound::Confirm);
    }

    engine.mods().set(looped, 0.4f, 1.1f);
    try_the_effects(engine, mod, tick);

    if (tick % 30 == 0) {
        engine.movie()->begin();
    }

    (void)engine.movie()->push(movie);
    (void)engine.movie()->heard(0);

    if (tick % 30 == 25) {
        engine.movie()->stop();
    }
}

}  // namespace

int main() {
    std::mt19937 random{1};
    const std::uint32_t sector = test::put_vag(test::noise_blocks(8'000, random), 44'100);
    const auto engine = std::make_unique<PlayingEngine>(test::disc_host());
    auto made = std::make_unique<ThreadedDevice>();
    ThreadedDevice& device = *made;
    const auto master = std::make_unique<Master>();
    constexpr std::array<BankSound, 1> kSounds{BankSound{.lasts = Lasts::Once}};
    const std::uint32_t bank = engine->sounds().load_bank(test::sounds::make_bank(kSounds));
    OutputParts parts;

    parts.device = std::move(made);
    // As the program does it (game/common/program/sound.cpp).
    parts.render_for = [&engine, &master](std::span<float> out, Layout layout) {
        engine->render(out, layout);
        master->finish(*engine, out, 0.9f, {}, layout);
    };
    parts.timeline = engine->timeline();
    auto output = std::make_unique<Output>(std::move(parts));

    engine->set_unheard(
        [](void* user) { return static_cast<Output*>(user)->core().unheard_frames(); }, output.get()
    );
    engine->heard_link()->clock = &output->core().heard();
    const std::uint32_t stream =
        engine->streams().play({.sector = sector, .volume = 0x400, .group = 2});
    std::vector<StreamState> states(4);
    bool locked = false;
    int reports = 0;
    SceneReport report;

    CHECK(stream != 0);

    std::atomic<bool> silent{false};
    std::optional<JoiningThread> chatting;

    chatting.emplace([&engine, &silent] { chat(*engine->chat(), silent); });

    // Two seconds of a game that is too slow, in a scene until the last quarter.
    for (int tick = 0; tick < 100; ++tick) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        engine->ticked();
        engine->scene_tick({.index = tick, .show_delay_ns = 20'000'000, .scene = tick < 75});
        (void)engine->streams().states(states);
        (void)engine->streams().remaining_ms(stream);
        (void)output->core().take_health();
        (void)output->core().device();
        (void)output->core().why_not();
        engine->heard_link()->extra_ns = tick * 100'000;
        play_the_rest(*engine, output->core(), bank, tick);
        locked = locked || engine->scenes()->now().stream != 0;
        reports += engine->scenes()->take_report(report) ? 1 : 0;

        // It is pulled out, and there is another.
        if (tick == 40) {
            device.lost_now = true;
        }
    }

    // The app is in the background for a while: neither the device nor the mixer goes on.
    output->rest(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const std::int64_t asked = device.asked;
    const std::int64_t mixed = engine->next_frame();

    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(device.asked == asked && engine->next_frame() == mixed && !output->core().playing());
    output->rest(false);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    CHECK(device.asked > asked && engine->next_frame() > mixed);
    silent = true;
    chatting.reset();
    CHECK(device.opened >= 3 && output->core().layout() == Layout::Headphones);
    CHECK(output->core().playing());
    CHECK(device.asked > 48'000);
    CHECK(output->core().heard().trust() == Trust::Reported);
    CHECK(locked && reports == 1);
    engine->set_unheard(nullptr, nullptr);
    engine->heard_link()->clock = nullptr;
    output.reset();

    return test::result();
}
