// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A scene's recording and its picture, from the game's tick to the speaker, on a made-up device in made-up
// time: each of the causes S1 to S7 that part the two (docs/taunter/SYNC.md) alone, for games of 50, 59.94
// and 60 ticks a second. The recording has a short tone every half a second, and what is measured is when
// each leaves the speaker against when its picture is on the screen: nothing the engine says of itself.

#include "taunter/streams/scene_sync.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <utility>
#include <vector>

#include "taunter/formats/adpcm.h"
#include "tests/check.h"
#include "tests/taunter/made_up_device.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/whole_core.h"

using namespace openrac;
using namespace openrac::taunter;
using openrac::test::g_time_ns;
using openrac::test::kMs;
using openrac::test::kSecond;

namespace {

constexpr std::uint32_t kDiscRate = 44'100;
// The tones: one every so many seconds, so long. Ten pitches in turn say which one is heard.
constexpr double kEvery = 0.5;
constexpr double kToneSeconds = 0.015;
constexpr int kPitches = 10;

// Returns the pitch of the tone number `tone`, in hertz.
double pitch(int tone) {
    return 1000.0 + 300.0 * (tone % kPitches);
}

// From a tick to its picture.
constexpr std::int64_t kShowNs = 25 * kMs;

// Puts the recording of tones, `seconds` long, on the disc. Returns its sector.
std::uint32_t put_tones(int seconds) {
    std::vector<std::int16_t> samples(static_cast<std::size_t>(seconds) * kDiscRate);

    for (std::size_t n = 0; n < samples.size(); ++n) {
        const double at = static_cast<double>(n) / kDiscRate;
        const double in = std::fmod(at, kEvery);

        // The first is half a second in.
        if (at >= kEvery && in < kToneSeconds) {
            samples[n] = static_cast<std::int16_t>(
                12'000.0
                * std::sin(2.0 * std::numbers::pi * pitch(static_cast<int>(at / kEvery)) * in)
                * std::sin(std::numbers::pi * in / kToneSeconds)
            );
        }
    }

    return test::put_vag(assets::encode_adpcm(samples, false), kDiscRate);
}

// Puts one steady tone of `hertz`, `seconds` long, on the disc. Returns its sector.
std::uint32_t put_tone(double hertz, int seconds) {
    const std::vector<std::int16_t> samples =
        test::sounds::sine(hertz, kDiscRate, static_cast<std::size_t>(seconds) * kDiscRate, 0.3);

    return test::put_vag(assets::encode_adpcm(samples, false), kDiscRate);
}

// A game's scene and the device it is played on.
struct Scene {
    double base = 60.0;                    // The ticks a second the game means to run.
    double video = 60'000.0 / 1001.0;      // Those the recording was made for.
    std::uint32_t sector = 0;              // The recording.
    double length = 20.0;                  // How long it is.
    std::function<double(double)> rate{};  // The ticks it runs, by the second; empty for base.
    std::function<void(test::MadeUpDevice&)> device{};  // Sets the device up.
    // Called each tick with the scene's second.
    std::function<void(double, test::MadeUpOutput&)> each{};
    std::function<void(double, Recordings&, std::uint32_t)> game{};  // The same for the game.
    std::function<double(double)> stood{};  // The ticks it stood before the recording's second.
    std::int32_t group = 2;                 // Its volume group.
    std::int64_t own_delay_ns = 0;          // The player's own delay for the device.
    std::function<bool(double)>
        pauses{};                   // Whether the game says it is in no scene, by the second.
    bool uneven = false;            // Every other tick comes late, the next one at once.
    bool locked = true;             // Whether the engine is told that it is a scene.
    Filter filter = Filter::Clean;  // How samples are read.
};

// One tone: where it is in the recording, and by how many ms of the recording it was early.
struct Heard {
    double at = 0.0;
    double early = 0.0;
};

// What came of a scene.
struct Result {
    std::vector<Heard> tones{};          // The tones heard.
    std::vector<float> mix{};            // What the device was given, one side.
    std::vector<SceneReport> reports{};  // The engine's own word.
    double steepest = 0.0;               // The largest step from one frame to the next.
};

// Plays a scene.
class Player {
public:
    explicit Player(Scene scene) : m_scene(std::move(scene)) {
        m_core->mixer.streams().heard().clock = &m_output.core->heard();
        m_core->mixer.streams().heard().extra_ns = m_scene.own_delay_ns;
    }

    // Plays it to its end.
    Result play() {
        std::mt19937 random{1};
        std::uniform_int_distribution<std::int64_t> late(0, 2 * kMs);

        // The device is there before the scene.
        m_output.pass(300 * kMs);
        const std::int64_t begin = g_time_ns;
        double due = 0.0;

        // Tick after tick, the recording at the first.
        while (due < m_scene.length) {
            const bool lags = m_scene.uneven && m_ticks.size() % 2 == 0;
            const std::int64_t at =
                begin + static_cast<std::int64_t>(due * 1e9) + (lags ? 16 * kMs : late(random));

            m_output.pass(at - g_time_ns);
            tick(due);
            due += 1.0 / (m_scene.rate ? m_scene.rate(due) : m_scene.base);
        }

        // The end of the scene, and what is still on its way.
        m_over = true;
        m_core->recordings.lock_scene(false);
        m_output.pass(200 * kMs);
        m_core->registry.tick();
        m_output.pass(800 * kMs);

        return result();
    }

private:
    // The game's tick `due` seconds into the scene.
    void tick(double due) {
        m_core->registry.tick();
        m_core->recordings.tick();
        m_core->fill();

        if (m_ticks.empty()) {
            m_stream = m_core->recordings.play(
                {.sector = m_scene.sector, .volume = 0x400, .group = m_scene.group}
            );
        }

        if (m_scene.each) {
            m_scene.each(due, m_output);
        }

        if (m_scene.game) {
            m_scene.game(due, m_core->recordings, m_stream);
        }

        m_core->registry.send(
            SceneTick{
                .index = static_cast<std::int64_t>(m_ticks.size()),
                .time_ns = g_time_ns,
                .show_ns = static_cast<std::int32_t>(kShowNs),
                .tick_rate = static_cast<float>(m_scene.base),
                .video_rate = static_cast<float>(m_scene.video),
            }
        );
        m_core->recordings.lock_scene(m_scene.locked && !(m_scene.pauses && m_scene.pauses(due)));
        m_ticks.push_back(g_time_ns);
        check_answers();
    }

    // Checks that what the game is told of the recording goes one way, whatever its tempo.
    void check_answers() {
        std::array<StreamState, 4> states{};

        // It has ended.
        if (m_core->recordings.states(states) == 0) {
            return;
        }

        const std::int32_t left = m_core->recordings.remaining_ms(m_stream);

        CHECK(states[0].heard >= m_heard);
        // A millisecond is what rounding does.
        CHECK(m_left == 0 || left <= m_left + 1);
        m_heard = states[0].heard;
        m_left = left;
    }

    // Returns the recording's second whose picture was on the screen at `time_ns`, for a recording that is
    // near its second `at` then.
    [[nodiscard]] double picture_at(double time_ns, double at) const {
        const auto time = static_cast<std::int64_t>(time_ns) - kShowNs;
        const auto after = std::ranges::upper_bound(m_ticks, time);
        const auto next = std::clamp<std::ptrdiff_t>(
            after - m_ticks.begin(), 1, static_cast<std::ptrdiff_t>(m_ticks.size()) - 1
        );
        const std::int64_t from = m_ticks[static_cast<std::size_t>(next) - 1];
        const std::int64_t to = m_ticks[static_cast<std::size_t>(next)];
        const double tick = static_cast<double>(next - 1)
                            + static_cast<double>(time - from) / static_cast<double>(to - from);

        return (tick - (m_scene.stood ? m_scene.stood(at) : 0.0)) / m_scene.video;
    }

    // Finds the tones in what the device was given.
    Result result() {
        const std::vector<float>& got = m_output.device->got;
        Result result{.mix = got};
        double sum = 0.0;
        double weighted = 0.0;
        std::size_t last = 0;

        // The middle of each, by its energy.
        for (std::size_t n = 0; n < got.size(); ++n) {
            const double energy = static_cast<double>(got[n]) * got[n];

            result.steepest = std::max(
                result.steepest, n > 0 ? std::abs(static_cast<double>(got[n]) - got[n - 1]) : 0.0
            );

            if (energy > 0.0009) {
                sum += energy;
                weighted += energy * static_cast<double>(n);
                last = n;
            }

            // It is over: a tenth of a second of silence.
            if (sum > 0.0 && n > last + 4'800) {
                const double heard = middle_ns(weighted / sum);
                const int heard_pitch = find_pitch(static_cast<std::size_t>(weighted / sum));
                double nearest = 1e9;
                double at = 0.0;

                // The one of that pitch that was to be then, as nearly as any.
                for (int tone = heard_pitch > 0 ? heard_pitch : kPitches; tone < 200;
                     tone += kPitches) {
                    const double middle = tone * kEvery + kToneSeconds / 2.0;
                    const double early = (middle - picture_at(heard, middle)) * 1000.0;

                    if (std::abs(early) < std::abs(nearest)) {
                        nearest = early;
                        at = middle;
                    }
                }

                sum = 0.0;
                weighted = 0.0;

                // After the scene there is no picture.
                if (heard > static_cast<double>(m_ticks.back())) {
                    break;
                }

                result.tones.push_back({at, nearest});
            }
        }

        SceneReport report;

        // Read here, as the game's thread.
        while (m_core->mixer.streams().sync().take_report(report)) {
            result.reports.push_back(report);
        }

        return result;
    }

    // Returns which of the pitches the tone around the frame `middle` has.
    [[nodiscard]] int find_pitch(std::size_t middle) const {
        const std::vector<float>& got = m_output.device->got;
        int best = 0;
        double most = 0.0;

        // The one there is most of.
        for (int tone = 0; tone < kPitches; ++tone) {
            const double turn = 2.0 * std::numbers::pi * pitch(tone) / 48'000.0;
            double real = 0.0;
            double imaginary = 0.0;

            for (std::size_t n = middle - 360; n < middle + 360; ++n) {
                real += got[n] * std::cos(turn * static_cast<double>(n));
                imaginary += got[n] * std::sin(turn * static_cast<double>(n));
            }

            if (const double level = real * real + imaginary * imaginary; level > most) {
                most = level;
                best = tone;
            }
        }

        return best;
    }

    // Returns when the frame `n`, with its fraction, left the speaker.
    [[nodiscard]] double middle_ns(double n) const {
        const auto whole = static_cast<std::int64_t>(n);

        return m_output.device->heard_ns(whole) + (n - static_cast<double>(whole)) * 1e9 / 48'000.0;
    }

    Scene m_scene;  // What is played.
    std::unique_ptr<test::WholeCore> m_core =
        std::make_unique<test::WholeCore>(m_scene.filter);  // The engine.
    test::MadeUpOutput m_output{
        std::nullopt,
        m_scene.device,
        {},
        {.render =
             [this](std::span<float> out) {
                 // Without a tick for a tenth of a second the sound waits for the game (control/hold.h).
                 m_core->mixer.render(
                     out, !m_ticks.empty() && !m_over && g_time_ns - m_ticks.back() > 100 * kMs
                 );
             },
         .timeline = &m_core->timeline()}
    };
    std::vector<std::int64_t> m_ticks;  // When each tick ran.
    bool m_over = false;                // The game has ended; the sound goes on.
    std::uint32_t m_stream = 0;         // The recording.
    std::uint64_t m_heard = 0;          // What the game was told last: what was heard of it,
    std::int32_t m_left = 0;            // and what is left, in ms.
};

// Returns the largest error of the tones whose place is from `from` to `to`, in ms.
double largest(const Result& result, double from, double to = 1e9) {
    double most = 0.0;

    for (const Heard& tone : result.tones) {
        if (tone.at >= from && tone.at < to) {
            most = std::max(most, std::abs(tone.early));
        }
    }

    return most;
}

// Prints what came of `what`.
void say(const char* what, const Scene& scene, const Result& result, double from) {
    std::printf(
        "%5.2f %-34s %3zu tones, %5.1f ms at most from the 4th second, %5.1f from %4.1f\n",
        scene.video,
        what,
        result.tones.size(),
        largest(result, 4.0),
        largest(result, from),
        from
    );
}

// A game: what it means to run, and what its recordings were made for.
struct Game {
    double base = 60.0;
    double video = 60.0;
};

// Every cause for a game, with the plan's targets.
void every_cause(const Game& game, std::uint32_t sector) {
    const Scene usual{game.base, game.video, sector};

    {
        // S1: it does not hold its rate; a sixth slower from the 6th second to the 12th.
        Scene scene = usual;

        scene.rate = [&game](double at) {
            return at > 6.0 && at < 12.0 ? game.base * 5.0 / 6.0 : game.base;
        };
        const Result result = Player(scene).play();

        say("S1 a sixth slower", scene, result, 15.0);
        CHECK(largest(result, 4.0) <= 60.0);
        // The slower stretch has 5 seconds of the recording: until its 11th.
        CHECK(largest(result, 8.6, 11.0) <= 20.0 && largest(result, 14.0) <= 20.0);
    }

    {
        // S1, deeper: half its rate from the 6th second on.
        Scene scene = usual;

        scene.rate = [&game](double at) {
            return at > 6.0 ? game.base / 2.0 : game.base;
        };
        const Result result = Player(scene).play();

        say("S1 half as fast", scene, result, 8.5);
        CHECK(largest(result, 4.0) <= 245.0 && largest(result, 8.5) <= 25.0);
    }

    {
        // S2: its clock is not the one the recording was made for; 90 seconds of it.
        Scene scene = usual;

        scene.base = game.video * 1.001;
        scene.length = 88.0;
        const Result result = Player(scene).play();

        say("S2 0.1 % too fast, 88 s", scene, result, 4.0);
        CHECK(largest(result, 1.0) <= 20.0);
    }

    // S3: the device's clock, both ways.
    for (const double speed : {1.0002, 0.9998}) {
        Scene scene = usual;

        scene.device = [speed](test::MadeUpDevice& device) {
            device.speed = speed;
        };
        scene.length = 88.0;
        const Result result = Player(scene).play();

        say("S3 200 ppm, 88 s", scene, result, 4.0);
        CHECK(largest(result, 1.0) <= 20.0);
    }

    {
        // S4: the mixer is 80 ms late once.
        Scene scene = usual;
        bool done = false;

        scene.each = [&done](double at, test::MadeUpOutput& output) {
            output.mixer_late = [&done, at]() -> std::int64_t {
                return at > 8.0 && !std::exchange(done, true) ? 80 * kMs : 0;
            };
        };
        const Result result = Player(scene).play();

        say("S4 the mixer 80 ms late", scene, result, 12.0);
        CHECK(done && largest(result, 4.0) <= 90.0 && largest(result, 12.0) <= 20.0);
        // Nothing of it was left out.
        CHECK(result.tones.size() >= 38);
    }

    {
        // S5: the device is gone for two seconds.
        Scene scene = usual;

        scene.each = [](double at, test::MadeUpOutput& output) {
            output.device->broken = at > 6.0 && at < 8.0;
            output.device->is_lost = output.device->is_lost || (at > 6.0 && at < 6.05);
        };
        const Result result = Player(scene).play();

        say("S5 no device for 2 s", scene, result, 13.0);
        CHECK(largest(result, 13.0) <= 20.0);
    }

    {
        // S6: a device that is heard 200 ms later.
        Scene scene = usual;

        scene.device = [](test::MadeUpDevice& device) {
            device.extra = 9'600;
        };
        const Result result = Player(scene).play();

        say("S6 200 ms later", scene, result, 4.5);
        CHECK(largest(result, 4.5) <= 20.0);
    }

    {
        // S6, and the device does not say so: 180 ms of the 200. The player's own setting has them.
        Scene scene = usual;

        scene.device = [](test::MadeUpDevice& device) {
            device.extra = 9'600;
            device.say = [](DevicePosition position) {
                position.frame += position.frame > 0 ? 8'640 : 0;
                return position;
            };
        };
        scene.own_delay_ns = 180 * kMs;
        const Result result = Player(scene).play();

        say("S6 200 ms, by the player's setting", scene, result, 4.5);
        CHECK(largest(result, 4.5) <= 20.0);
    }

    {
        // S6 and S1.
        Scene scene = usual;

        scene.device = [](test::MadeUpDevice& device) {
            device.extra = 9'600;
        };
        scene.rate = [&game](double at) {
            return at > 8.0 ? game.base * 5.0 / 6.0 : game.base;
        };
        const Result result = Player(scene).play();

        say("S6 and S1", scene, result, 11.0);
        CHECK(largest(result, 5.0) <= 80.0 && largest(result, 11.0) <= 20.0);
    }

    {
        // The same without a lock, so that it is known what the tests above are worth.
        Scene scene = usual;

        scene.locked = false;
        scene.rate = [&game](double at) {
            return at > 6.0 && at < 12.0 ? game.base * 5.0 / 6.0 : game.base;
        };
        const Result result = Player(scene).play();

        say("(S1 with nothing done)", scene, result, 12.0);
        CHECK(largest(result, 12.0) > 200.0 && result.reports.empty());
    }
}

// S7: a recording is heard the same time after the call, wherever between two quanta that was.
void s7_every_call_alike(std::uint32_t sector) {
    double least = 1e9;
    double most = -1e9;

    // Games of all three rates, so that the ticks lie differently.
    for (const Game game : {Game{50.0, 50.0}, Game{60.0, 59.94}, Game{60.0, 60.0}}) {
        for (int n = 0; n < 7; ++n) {
            g_time_ns += n * 700'000;
            Scene scene{game.base, game.base, sector, 1.0};

            scene.locked = false;
            const Result result = Player(scene).play();

            CHECK(!result.tones.empty());
            least = std::min(least, result.tones.front().early);
            most = std::max(most, result.tones.front().early);
        }
    }

    std::printf("S7 the same call, heard within %.2f ms\n", most - least);
    // The ticks themselves are up to 2 ms late, which is in both.
    CHECK(most - least < 1.0);
}

// Returns how much of the mix `result` from the scene's second `from`, `seconds` of it, is a tone of
// `hertz`, in dB over all the rest.
double tone_db(const Result& result, double from, double hertz, double seconds) {
    // The device began a little before the scene.
    const auto first = static_cast<std::size_t>((from + 0.3) * 48'000.0);
    std::vector<float> both;

    // The finder wants both sides.
    for (std::size_t n = first; n < first + static_cast<std::size_t>(seconds * 48'000.0); ++n) {
        both.push_back(result.mix[n]);
        both.push_back(result.mix[n]);
    }

    return test::sounds::find_tone(both, hertz).over_rest_db;
}

// A recording that is made slower keeps its pitch, and nothing clicks on the way there and back.
void slowed_but_not_lower(std::uint32_t sector, double hertz) {
    Scene scene{60.0, 60.0, sector};

    scene.rate = [](double at) {
        return at > 5.0 && at < 10.0 ? 50.0 : 60.0;
    };
    const Result result = Player(scene).play();
    const double kept = tone_db(result, 8.0, hertz, 1.0);
    // It may still go by a thousandth, 1.7 cents, or not: so only for a moment.
    const double back = tone_db(result, 18.0, hertz, 0.05);
    // The steepest a sine of that level is.
    const double sine = 0.3 * 2.0 * std::numbers::pi * hertz / 48'000.0;

    std::printf(
        "a tone at 50 ticks: %.0f dB over the rest, afterwards %.0f; the steepest step %.2f of its "
        "own\n",
        kept,
        back,
        result.steepest / sine
    );
    // The stretcher goes on at whole frames, so a tone's phase strays by a few degrees over a second: a third of a
    // cent.
    CHECK(kSlowing != Slowing::Stretch || kept > 20.0);
    CHECK(back > 30.0);
    CHECK(result.steepest < sine * 1.5);
    CHECK(result.reports.size() == 1 && result.reports.front().stretched > 5.0f);
    CHECK(std::abs(result.reports.front().slowest - 50.0f / 60.0f) < 0.06f);
}

// More than a second is not caught up but jumped, or waited for; then it is with its picture again.
void too_far(std::uint32_t sector) {
    Scene scene{60.0, 60.0, sector};

    // The game runs twice as fast for two seconds: a scene that is skipped through.
    scene.rate = [](double at) {
        return at > 5.0 && at < 7.0 ? 120.0 : 60.0;
    };
    scene.length = 40.0;
    const Result late = Player(scene).play();

    // What is under a second is caught up at a twentieth of the tempo.
    say("left behind by 2 s", scene, late, 30.0);
    CHECK(largest(late, 30.0) <= 20.0);
    CHECK(late.reports.size() == 1 && late.reports.front().jumps > 0);

    // And stands as good as still for three.
    scene.length = 20.0;
    scene.rate = [](double at) {
        return at > 5.0 && at < 8.0 ? 6.0 : 60.0;
    };
    const Result early = Player(scene).play();

    say("ahead by 2 s", scene, early, 9.0);
    CHECK(largest(early, 9.0) <= 20.0);
    CHECK(early.reports.size() == 1 && early.reports.front().jumps > 0);
}

// The game pauses its recording: nothing is to be caught up afterwards.
void paused(std::uint32_t sector) {
    Scene scene{60.0, 60.0, sector};

    scene.game = [](double at, Recordings& recordings, std::uint32_t stream) {
        // For two seconds, 120 ticks.
        recordings.pause(stream, at > 5.24 && at < 7.24);
    };
    scene.stood = [](double at) {
        return at > 5.25 ? 120.0 : 0.0;
    };
    const Result result = Player(scene).play();

    say("paused for 2 s", scene, result, 5.0);
    CHECK(largest(result, 1.0) <= 20.0);
    CHECK(result.reports.size() == 1 && result.reports.front().jumps == 0);
}

// The game loads for half a second in a scene: the sound plays on for a tenth of one, then stands, and nothing
// more than that tenth has to be made up for.
void the_game_loads(std::uint32_t sector) {
    Scene scene{60.0, 60.0, sector};

    scene.rate = [](double at) {
        return at > 5.24 && at < 5.25 ? 2.0 : 60.0;
    };
    const Result result = Player(scene).play();

    say("the game loads for 0.5 s", scene, result, 8.0);
    CHECK(result.reports.size() == 1 && std::abs(result.reports.front().largest_ever) < 110.0f);
    CHECK(largest(result, 1.0) <= 110.0 && largest(result, 8.0) <= 20.0);
}

// Ticks that come in pairs, as a computer gives that is just fast enough: the sound goes by their middle, and
// runs neither ahead nor behind in the long run.
void uneven_ticks(std::uint32_t sector) {
    Scene scene{60.0, 60.0, sector, 60.0};

    scene.uneven = true;
    const Result result = Player(scene).play();

    say("ticks in pairs, 60 s", scene, result, 4.0);
    // Up to 8 ms of it are the picture's own: what is measured goes by each tick.
    CHECK(largest(result, 4.0) <= 28.0);
    CHECK(result.reports.size() == 1 && std::abs(result.reports.front().largest) <= 20.0f);
}

// The game is in no scene for a moment, or between two that share a recording: it is kept in step in the
// second one too.
void scene_after_scene(std::uint32_t sector) {
    for (const double gap : {0.1, 4.0}) {
        Scene scene{60.0, 60.0, sector};

        scene.pauses = [gap](double at) {
            return at > 5.0 && at < 5.0 + gap;
        };
        scene.rate = [gap](double at) {
            return at > 6.0 + gap ? 50.0 : 60.0;
        };
        const Result result = Player(scene).play();

        say("no scene for a moment", scene, result, 15.0);
        CHECK(largest(result, 1.0) <= 60.0 && largest(result, 15.0) <= 20.0);
        CHECK(result.reports.size() == 2);
    }
}

// What is no scene's is left alone: music.
void left_alone(std::uint32_t sector) {
    Scene scene{60.0, 60.0, sector, 10.0};

    scene.rate = [](double) {
        return 50.0;
    };
    scene.locked = false;
    const Result nothing = Player(scene).play();

    scene.locked = true;
    scene.group = 1;
    CHECK(Player(scene).play().mix == nothing.mix);
}

}  // namespace

int main() {
    const std::uint32_t tones = put_tones(100);

    s7_every_call_alike(tones);

    for (const Game game : {Game{60.0, 60'000.0 / 1001.0}, Game{60.0, 60.0}, Game{50.0, 50.0}}) {
        every_cause(game, tones);
    }

    slowed_but_not_lower(put_tone(440.0, 30), 440.0);
    too_far(tones);
    paused(tones);
    the_game_loads(tones);
    uneven_ticks(tones);
    scene_after_scene(tones);
    left_alone(tones);

    return openrac::test::result();
}
