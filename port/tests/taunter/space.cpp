// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Sounds with a place in the four outputs: each comes from where it is, nothing jumps while it goes around the
// listener, the game's sounds keep the volume the game gives them, and a device with too few loudspeakers gets stereo.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <string_view>
#include <vector>

#include "taunter/mix/float_mode.h"
#include "taunter/mix/limiter.h"
#include "taunter/spatial/hrtf.h"
#include "taunter/spatial/layout.h"
#include "taunter/spatial/panner.h"
#include "taunter/streams/chat_player.h"
#include "tests/check.h"
#include "tests/taunter/made_up_device.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/realtime_guard.h"
#include "tests/taunter/whole_core.h"

using namespace openrac;
using namespace openrac::taunter;
using test::WholeCore;
using test::sounds::BankSound;
using test::sounds::Lasts;

namespace {

constexpr std::size_t kQuantum = 240;

// The four, with their names.
constexpr std::array<std::pair<Layout, std::string_view>, 4> kLayouts{
    {{Layout::Stereo, "stereo"},
     {Layout::Headphones, "headphones"},
     {Layout::Surround51, "surround51"},
     {Layout::Surround71, "surround71"}}
};

// Returns the direction `degrees` to the right of the front, `up` above the ears, `far` away.
Direction towards(double degrees, double up = 0.0, float far = 1.0f) {
    const double turn = degrees * std::numbers::pi / 180.0;
    const double height = up * std::numbers::pi / 180.0;

    return {
        far * static_cast<float>(std::sin(turn) * std::cos(height)),
        far * static_cast<float>(std::sin(height)),
        far * static_cast<float>(std::cos(turn) * std::cos(height))
    };
}

// Returns the root of the mean square of channel `channel` of `mix`, frames `from` to `to`.
double loudness(
    std::span<const float> mix,
    std::size_t channels,
    std::size_t channel,
    std::size_t from,
    std::size_t to
) {
    double sum = 0.0;

    for (std::size_t n = from; n < to; ++n) {
        const double sample = mix[n * channels + channel];

        sum += sample * sample;
    }

    return std::sqrt(sum / static_cast<double>(to - from));
}

// Returns the loudness of all channels together.
double all(std::span<const float> mix, std::size_t channels, std::size_t from, std::size_t to) {
    double sum = 0.0;

    for (std::size_t c = 0; c < channels; ++c) {
        const double one = loudness(mix, channels, c, from, to);

        sum += one * one;
    }

    return std::sqrt(sum);
}

// Returns `frames` frames of noise like speech has it: quieter the higher, the same every time.
std::vector<float> noise(std::size_t frames, float level) {
    std::mt19937 random(9);
    std::vector<float> samples(frames);
    float low = 0.0f;

    for (float& sample : samples) {
        const float white = static_cast<float>(random() % 2'001) / 1'000.0f - 1.0f;

        low += (white - low) * 0.15f;
        sample = low * level * 3.0f;
    }

    return samples;
}

// Returns what `said` is in `layout`, going where `where` has it at each 10 ms.
template <typename Where>
std::vector<float> spoken(Layout layout, std::span<const float> said, const Where& where) {
    const auto player = std::make_unique<ChatPlayer>();
    std::vector<float> out;

    for (std::size_t at = 0; at + kChatPart <= said.size(); at += kChatPart) {
        const SoundSpot spot{.placed = true, .direction = where(at)};

        CHECK(player->push(0, {said.subspan(at, kChatPart), spot, 1.0f, at == 0}));

        for (int part = 0; part < 2; ++part) {
            const std::size_t from = out.size();

            out.resize(from + kQuantum * channels_of(layout));
            const test::RealtimeGuard guard;

            player->add_to(std::span(out).subspan(from), layout, 1.0f);
        }
    }

    return out;
}

// The shares: the same power in every direction, no step from one degree to the next, and among loudspeakers only the
// two next to it.
void shares() {
    for (const auto& [layout, name] : kLayouts) {
        for (const double up : {0.0, 20.0, 45.0, 70.0, 90.0, -30.0, -90.0}) {
            Pan before = pan_here(layout, towards(-1.0, up));

            for (int degree = 0; degree < 360; ++degree) {
                const Pan now = pan_here(layout, towards(degree, up));
                double power = 0.0;
                int heard = 0;

                for (std::size_t n = 0; n < kMostFeeds; ++n) {
                    power += static_cast<double>(now.gain[n]) * now.gain[n];
                    heard += now.gain[n] > 0.001f ? 1 : 0;
                    CHECK(std::abs(now.gain[n] - before.gain[n]) < 0.06f);
                    CHECK(n < feeds_of(layout) || now.gain[n] == 0.0f);
                }

                // Stereo has its own law, that of the voice chat.
                CHECK(layout == Layout::Stereo || std::abs(power - kPlacedPower) < 0.001);
                CHECK(layout == Layout::Stereo || up != 0.0 || heard <= 2);
                before = now;
            }
        }
    }

    // The low frequencies' loudspeaker gets nothing.
    CHECK(pan_here(Layout::Surround71, towards(77.0, 12.0)).gain[3] == 0.0f);

    // Straight at a loudspeaker it is the only one.
    for (const auto& [degree, channel] :
         {std::pair{0, 2}, {-30, 0}, {30, 1}, {-110, 4}, {110, 5}}) {
        CHECK(
            std::abs(
                pan_here(Layout::Surround51, towards(degree))
                    .gain[static_cast<std::size_t>(channel)]
                - 0.7071f
            )
            < 0.001f
        );
    }

    for (const auto& [degree, channel] : {std::pair{-90, 6}, {90, 7}, {-150, 4}, {150, 5}}) {
        CHECK(
            std::abs(
                pan_here(Layout::Surround71, towards(degree))
                    .gain[static_cast<std::size_t>(channel)]
                - 0.7071f
            )
            < 0.001f
        );
    }
}

// Left, right, front, back and up, as they are heard.
void directions() {
    const std::vector<float> said = noise(24'000, 0.2f);
    const auto from = [&said](Layout layout, double degrees, double up = 0.0) {
        return spoken(layout, said, [&](std::size_t) { return towards(degrees, up); });
    };
    const auto side = [](std::span<const float> mix, std::size_t channels, std::size_t channel) {
        return loudness(mix, channels, channel, 4'800, 24'000);
    };

    for (const auto& [layout, name] : kLayouts) {
        const std::size_t channels = channels_of(layout);
        const std::vector<float> left = from(layout, -90.0);
        const std::vector<float> right = from(layout, 90.0);

        // Together with the loudspeakers behind them.
        const auto sides = [&](std::span<const float> mix, std::size_t channel) {
            double sum = 0.0;

            for (std::size_t c = channel; c < channels; c += c < 2 ? 4 - channel + channel : 2) {
                sum += std::pow(side(mix, channels, c), 2.0);
            }

            return std::sqrt(sum);
        };

        CHECK(sides(left, 0) > 2.0 * sides(left, 1));
        CHECK(sides(right, 1) > 2.0 * sides(right, 0));
        // One is the other's mirror image.
        CHECK(std::abs(sides(left, 0) / sides(right, 1) - 1.0) < 0.001);

        const std::vector<float> front = from(layout, 0.0);
        const std::vector<float> back = from(layout, 180.0);
        const std::vector<float> above = from(layout, 0.0, 90.0);

        for (const std::vector<float>& middle : {front, back, above}) {
            CHECK(std::abs(sides(middle, 0) / sides(middle, 1) - 1.0) < 0.001 || channels > 2);
        }

        // From behind it is something else, by its tone or its loudspeakers.
        double other = 0.0;

        for (std::size_t n = 0; n < front.size(); ++n) {
            other += std::abs(static_cast<double>(front[n]) - back[n]);
        }

        CHECK(other / static_cast<double>(front.size()) > 0.005);

        // Up is another place than ahead, but in stereo, which has none.
        CHECK((front == above) == (layout == Layout::Stereo));
    }

    // In headphones the far ear hears it later: from the left the right one by 0.4 to 0.9 ms.
    std::vector<float> click(4'800);

    click[960] = 0.6f;
    const std::vector<float> heard =
        spoken(Layout::Headphones, click, [](std::size_t) { return towards(-90.0); });
    std::array<std::size_t, 2> first{};

    for (std::size_t ear = 0; ear < 2; ++ear) {
        float most = 0.0f;

        for (std::size_t n = 0; n < heard.size() / 2; ++n) {
            most = std::max(most, std::abs(heard[n * 2 + ear]));
        }

        while (std::abs(heard[first[ear] * 2 + ear]) < most / 10.0f) {
            ++first[ear];
        }
    }

    CHECK(first[1] > first[0] + 19 && first[1] < first[0] + 43);
}

// Around the listener in four seconds: the loudness goes in no step, and nothing clicks.
void around_the_listener() {
    const std::vector<float> said = noise(192'000, 0.2f);
    std::vector<float> tone(192'000);

    for (std::size_t n = 0; n < tone.size(); ++n) {
        tone[n] = 0.3f * std::sin(static_cast<float>(n % 48'000) * 0.0523599f);
    }

    const auto where = [](std::size_t frame) {
        return towards(static_cast<double>(frame) * 360.0 / 192'000.0);
    };

    for (const auto& [layout, name] : kLayouts) {
        const std::size_t channels = channels_of(layout);
        const std::vector<float> mix = spoken(layout, said, where);
        // Against itself standing still, so that the noise's own unrest does not count.
        const std::vector<float> still =
            spoken(layout, said, [](std::size_t) { return towards(0.0); });
        double low = 1e9;
        double high = 0.0;
        double step = 0.0;
        double before = 0.0;

        // Every 50 ms.
        for (std::size_t at = 2'400; at + 2'400 <= said.size(); at += 2'400) {
            const double level =
                20.0
                * std::log10(
                    all(mix, channels, at, at + 2'400) / all(still, channels, at, at + 2'400)
                );

            step = at == 2'400 ? 0.0 : std::max(step, std::abs(level - before));
            low = std::min(low, level);
            high = std::max(high, level);
            before = level;
        }

        const std::vector<float> round = spoken(layout, tone, where);
        double steepest = 0.0;

        for (std::size_t n = channels; n < round.size(); ++n) {
            steepest =
                std::max(steepest, std::abs(static_cast<double>(round[n]) - round[n - channels]));
        }

        std::printf(
            "%s: once around in 4 s: %.1f to %.1f dB against the front, %.2f dB at most in 50 ms\n",
            name.data(),
            low,
            high,
            step
        );
        CHECK(step < 1.0);
        // The tone itself goes by 0.0157 a frame at most, and is no louder than twice itself anywhere.
        CHECK(steepest < 0.0157 * 2.0);
    }
}

// ---- The game's sounds ----

// Mixes the next `blocks` blocks of `core` for `layout`.
std::vector<float> mix(WholeCore& core, Layout layout, int blocks) {
    const std::size_t channels = channels_of(layout);
    std::vector<float> out;
    std::vector<float> front(kQuantum * 2);
    std::vector<float> around(kQuantum * (channels - 2));

    for (int n = 0; n < blocks; ++n) {
        {
            const test::RealtimeGuard guard;

            core.mixer.Renderer::render(front, core.held, layout, around);
        }

        core.registry.tick();

        for (std::size_t frame = 0; frame < kQuantum; ++frame) {
            out.insert(out.end(), &front[frame * 2], &front[frame * 2] + 2);
            out.insert(
                out.end(),
                around.begin() + static_cast<std::ptrdiff_t>(frame * (channels - 2)),
                around.begin() + static_cast<std::ptrdiff_t>((frame + 1) * (channels - 2))
            );
        }
    }

    return out;
}

// Returns a core with a bank of long sounds, and the bank.
std::pair<std::unique_ptr<WholeCore>, std::uint32_t> core_with_sounds() {
    auto core = std::make_unique<WholeCore>(Filter::Clean, true, kUsualBuses);
    constexpr std::array<BankSound, 1> kSounds{BankSound{.lasts = Lasts::LongRelease}};
    const std::uint32_t bank =
        core->registry.add_bank(test::make_playable_bank(test::sounds::make_bank(kSounds)));

    return {std::move(core), bank};
}

// A sound of the game keeps its volume in every layout, wherever it is and however far, and comes from the place the
// game's table says, or its pan before that. In stereo the place changes nothing at all.
void the_games_sounds() {
    const auto play = [](Layout layout, std::int32_t pan, const Direction* place) {
        const auto [core, bank] = core_with_sounds();
        const std::uint32_t sound = core->registry.play(bank, 0, {0x400, pan, 0, 0});

        CHECK(sound != 0);

        if (place != nullptr) {
            core->registry.place({sound, *place});
        }

        return mix(*core, layout, 40);
    };
    const Direction near = towards(-90.0, 0.0, 2.0f);
    const Direction far = towards(-90.0, 0.0, 200.0f);
    const std::vector<float> stereo = play(Layout::Stereo, 0, nullptr);

    CHECK(play(Layout::Stereo, 0, &near) == stereo);

    const auto level = [](std::span<const float> mix, Layout layout) {
        return all(mix, channels_of(layout), 2'400, 9'600);
    };
    const double usual = level(stereo, Layout::Stereo);

    for (const Layout layout : {Layout::Surround51, Layout::Surround71}) {
        // Without a place, and with one near and far.
        CHECK(std::abs(level(play(layout, 0, nullptr), layout) / usual - 1.0) < 0.02);
        CHECK(std::abs(level(play(layout, 0, &near), layout) / usual - 1.0) < 0.02);
        CHECK(std::abs(level(play(layout, 0, &far), layout) / usual - 1.0) < 0.02);
        // By its pan alone from the first frame: 270 is the left.
        const std::vector<float> panned = play(layout, 270, nullptr);
        const double in_stereo = level(play(Layout::Stereo, 270, nullptr), Layout::Stereo);

        CHECK(std::abs(level(panned, layout) / in_stereo - 1.0) < 0.02);
        CHECK(
            loudness(panned, channels_of(layout), layout == Layout::Surround51 ? 4 : 6, 0, 2'400)
            > 0.5
                  * loudness(
                      panned,
                      channels_of(layout),
                      layout == Layout::Surround51 ? 4 : 6,
                      2'400,
                      9'600
                  )
        );
        CHECK(loudness(panned, channels_of(layout), 1, 0, 9'600) == 0.0);
    }

    const double ears = level(play(Layout::Headphones, 0, &near), Layout::Headphones);

    CHECK(ears / usual > 0.7 && ears / usual < 1.8);
    CHECK(
        std::abs(ears / level(play(Layout::Headphones, 0, &far), Layout::Headphones) - 1.0) < 0.001
    );
}

// Stopped, held, let go on and moved in all of them: nothing clicks, nothing is left over.
void no_clicks() {
    for (const auto& [layout, name] : kLayouts) {
        const auto [core, bank] = core_with_sounds();
        const std::size_t channels = channels_of(layout);
        std::vector<float> all_of_it;
        const auto go = [&, &made = core](int blocks) {
            const std::vector<float> part = mix(*made, layout, blocks);

            all_of_it.insert(all_of_it.end(), part.begin(), part.end());

            return loudness(part, channels, 0, 0, part.size() / channels)
                   + all(part, channels, 0, part.size() / channels);
        };
        const std::uint32_t sound = core->registry.play(bank, 0, {0x400, 90, 0, 0});

        CHECK(go(20) > 0.0);
        const std::size_t begun = all_of_it.size();

        core->registry.place({sound, towards(170.0)});
        go(20);
        core->held = true;
        go(3);
        CHECK(go(5) == 0.0);
        core->held = false;
        CHECK(go(20) > 0.0);
        core->registry.stop_all();
        go(3);
        CHECK(go(5) == 0.0);

        double steepest = 0.0;
        double usual = 0.0;

        for (std::size_t n = channels * 480; n < all_of_it.size(); ++n) {
            double& most = n < begun ? usual : steepest;

            most = std::max(
                most, std::abs(static_cast<double>(all_of_it[n]) - all_of_it[n - channels])
            );
        }

        // A side may get all of what two shared, and headphones make some tones louder.
        CHECK(steepest < usual * 2.5);
    }
}

// ---- The device ----

// A device with as many loudspeakers as wanted is opened with them, and each gets its own sound; one with fewer plays
// stereo, and the output says so.
void the_device() {
    for (const std::size_t speakers : {2, 6, 8}) {
        test::MadeUpDevice* device = nullptr;
        Timeline timeline(&test::made_up_time);
        OutputParts parts;
        auto owned = std::make_unique<test::MadeUpDevice>();

        test::g_time_ns = 1'000'000'000;
        device = owned.get();
        device->speakers = speakers;
        parts.device = std::move(owned);
        parts.timeline = &timeline;
        // Each sample of a frame says which it is.
        parts.render_for = [](std::span<float> out, Layout layout) {
            for (std::size_t n = 0; n < out.size(); ++n) {
                out[n] = static_cast<float>(n % channels_of(layout) + 1) / 10.0f;
            }
        };

        const auto core = std::make_unique<OutputCore>(std::move(parts));
        const auto run = [&](int ms) {
            for (int n = 0; n < ms; ++n) {
                test::g_time_ns += 1'000'000;
                core->tend(test::g_time_ns);
                core->mix(test::g_time_ns);

                while (device->next_ask() <= test::g_time_ns) {
                    device->ask_next();
                }
            }
        };

        run(500);
        CHECK(device->channels == 2 && core->layout() == Layout::Stereo);

        for (const Layout wanted :
             {Layout::Headphones, Layout::Surround51, Layout::Surround71, Layout::Stereo}) {
            const bool fits = channels_of(wanted) <= speakers;

            core->set_layout(wanted);
            run(500);
            CHECK(core->layout() == (fits ? wanted : Layout::Stereo));

            // The last request: as many as the layout has, silence in the others.
            const std::span<const float> last =
                std::span(device->wide).last(device->channels * 100);

            for (std::size_t n = 0; n < last.size(); ++n) {
                const std::size_t c = n % device->channels;
                const float right =
                    c < channels_of(core->layout()) ? static_cast<float>(c + 1) / 10.0f : 0.0f;

                CHECK(std::abs(last[n] - right) < 0.0001f);
            }
        }
    }
}

// The limiter holds every side under the ceiling and turns them all down alike.
void limits_all_sides() {
    Limiter limiter;
    std::vector<float> mix(8 * 480);

    for (std::size_t n = 0; n < mix.size(); ++n) {
        mix[n] = n % 8 == 5 && n > 8 * 100 ? 1.96f : 0.4f;
    }

    limiter.process(mix, 8);
    CHECK(std::abs(mix[mix.size() - 3] - 0.98f) < 0.001f);
    CHECK(std::abs(mix[mix.size() - 1] - 0.2f) < 0.001f);
    CHECK(*std::ranges::max_element(mix) <= 0.9801f);
}

// ---- Eight at once ----

// Eight players walk around the listener and speak without a pause, in each of the four: never a gap. Prints what it
// costs.
void eight_moving_voices(int seconds) {
    const std::vector<float> said = noise(static_cast<std::size_t>(seconds) * 48'000, 0.08f);

    for (const auto& [layout, name] : kLayouts) {
        const std::size_t channels = channels_of(layout);
        const auto player = std::make_unique<ChatPlayer>();
        std::vector<float> out(kQuantum * channels);
        std::chrono::steady_clock::duration spent{};
        double quietest = 1e9;

        for (std::size_t at = 0; at + kChatPart <= said.size(); at += kChatPart) {
            for (std::size_t voice = 0; voice < kChatVoices; ++voice) {
                const double turn =
                    static_cast<double>(at) * static_cast<double>(voice + 1) / 1'600.0
                    + 45.0 * static_cast<double>(voice);
                const SoundSpot spot{
                    .placed = true,
                    .direction = towards(turn, 10.0 * static_cast<double>(voice) - 35.0, 4.0f)
                };
                // Each says something else.
                const std::size_t from = (at + voice * 4'800) % (said.size() - kChatPart);

                CHECK(player->push(
                    voice, {std::span(said).subspan(from, kChatPart), spot, 1.0f, at == 0}
                ));
            }

            for (int part = 0; part < 2; ++part) {
                std::ranges::fill(out, 0.0f);
                const auto began = std::chrono::steady_clock::now();
                {
                    const AudioFloatMode mode;

                    player->add_to(out, layout, 1.0f);
                }
                spent += std::chrono::steady_clock::now() - began;

                // From the second one on.
                if (at > 0) {
                    quietest = std::min(quietest, all(out, channels, 0, kQuantum));
                }
            }
        }

        CHECK(quietest > 0.005);
        std::printf(
            "%s: eight moving voices take %.2f %% of a core\n",
            name.data(),
            std::chrono::duration<double>(spent).count() * 100.0 / seconds
        );
    }
}

}  // namespace

int main() {
    shares();
    directions();
    around_the_listener();
    the_games_sounds();
    no_clicks();
    the_device();
    limits_all_sides();
    eight_moving_voices(20);

    return test::result();
}
