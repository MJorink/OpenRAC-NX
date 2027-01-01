// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A movie with a flash and a click every second, from its player to the speaker and the screen, on a made-up
// device in made-up time: whatever the device's delay, both are there together; the sound plays to its last
// sample; and it goes on without a device, through a slow picture, and over a game that stands.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

#include "game/common/program/movie_clock.h"
#include "taunter/control/movie_feed.h"
#include "tests/check.h"
#include "tests/taunter/made_up_device.h"
#include "tests/taunter/whole_core.h"

using namespace openrac;
using namespace openrac::taunter;
using test::g_time_ns;
using test::kMs;
using test::kSecond;

namespace {

constexpr int kRate = 48'000;
// From choosing a picture to its being on the screen.
constexpr std::int64_t kShowNs = 20 * kMs;
// A click: 5 ms of a tone.
constexpr std::int64_t kClick = 240;

// A movie and what it is played on.
struct Movie {
    int ticks = 60;                                           // The game's blanks a second.
    double fps = 30'000.0 / 1001.0;                           // Its pictures a second.
    int seconds = 12;                                         // How long it is.
    std::int64_t delay = 0;                                   // The device's own delay, in frames.
    std::function<void(double, test::MadeUpOutput&)> each{};  // Called each blank with the second.
    std::function<double(int)> pass{};                        // How long a blank takes, in seconds.
    std::function<bool(double)> held{};  // Whether the game stands, by the second.
};

// What came of it.
struct Result {
    std::vector<double> flashes;  // When each second's picture was on the screen, in seconds.
    std::vector<double> clicks;   // When each click left the speaker; below 0 for one nobody heard.
    double began = 0.0;           // When it began.
    double ended = 0.0;           // When it was over for its player.
    double silent_after = 0.0;    // How much sound came after stop(), in ms.
    bool went_back = false;       // Whether its time ever did.
};

// Returns the first picture of the full second `second` at `fps` pictures a second: the one with the flash.
std::int64_t flash_picture(std::int64_t second, double fps) {
    return static_cast<std::int64_t>(std::ceil(static_cast<double>(second) * fps - 1e-6));
}

// Returns the sample `n` of a movie of `fps` pictures a second, one side: a click as each flash begins.
std::int16_t sample(std::int64_t n, double fps) {
    // The one that begins about now.
    const std::int64_t second = (n + kRate / 2) / kRate;
    const std::int64_t in =
        n - std::llround(static_cast<double>(flash_picture(second, fps)) / fps * kRate);

    return second > 0 && in >= 0 && in < kClick
               ? static_cast<std::int16_t>(
                     16'000.0
                     * std::sin(2.0 * std::numbers::pi * 2000.0 * static_cast<double>(in) / kRate)
                 )
               : std::int16_t{0};
}

// Plays movies, one after the other.
class Player {
public:
    explicit Player(std::int64_t delay) : m_output(make_output(delay)) {
        m_core->mixer.streams().heard().clock = &m_output->core->heard();
        m_output->pass(500 * kMs);
    }

    // Plays `movie` to its end, or until `stop_at` seconds, when that is not 0. It is its player's loop
    // (program/movie.cpp) with a made-up picture.
    Result play(const Movie& movie, double stop_at = 0.0) {
        program::MovieClock clock(kRate, {.fields = movie.ticks});
        Result result;
        std::vector<std::int16_t> samples(clock.reserve() * 2);
        const std::int64_t length = std::int64_t{movie.seconds} * kRate;
        std::int64_t pushed = 0;
        double last = 0.0;
        double due = seconds();

        result.began = due;
        result.flashes.resize(static_cast<std::size_t>(movie.seconds), -1.0);
        result.clicks.resize(static_cast<std::size_t>(movie.seconds), -1.0);
        m_feed.begin();

        for (int blank = 0;; ++blank) {
            const double now = seconds() - result.began;
            const std::size_t wanted = clock.wanted(m_feed.queued());

            m_held = movie.held && movie.held(now);

            if (movie.each) {
                movie.each(now, *m_output);
            }

            // Past its end it is silence.
            for (std::size_t n = 0; n < wanted; ++n) {
                const std::int64_t at = pushed + static_cast<std::int64_t>(n);

                samples[n * 2] = samples[n * 2 + 1] =
                    at < length ? sample(at, movie.fps) : std::int16_t{0};
            }

            CHECK(m_feed.push(std::span(samples).first(wanted * 2)) == wanted);
            pushed += static_cast<std::int64_t>(wanted);
            const double heard = m_feed.heard(kShowNs);

            result.went_back = result.went_back || heard < last;
            last = heard;

            const auto picture = static_cast<std::int64_t>(std::floor(heard * movie.fps + 1e-6));

            // Each flash, the first time its picture is there.
            for (std::size_t s = 1; s < result.flashes.size(); ++s) {
                if (result.flashes[s] < 0.0
                    && picture >= flash_picture(static_cast<std::int64_t>(s), movie.fps)) {
                    result.flashes[s] = seconds() + static_cast<double>(kShowNs) / 1e9;
                }
            }

            // Over, or skipped.
            if (heard >= movie.seconds || (stop_at > 0.0 && now >= stop_at)) {
                break;
            }

            due += movie.pass ? movie.pass(blank) : 1.0 / movie.ticks;
            m_output->pass(
                std::max<std::int64_t>(static_cast<std::int64_t>(due * 1e9) - g_time_ns, 0)
            );
        }

        result.ended = seconds();
        const std::size_t given = m_output->device->got.size();

        m_feed.stop();
        m_output->pass(1 * kSecond);
        find_clicks(result, given);

        return result;
    }

private:
    // Returns the made-up time in seconds.
    static double seconds() { return static_cast<double>(g_time_ns) / 1e9; }

    // Makes the output, whose device has `delay` frames of its own.
    std::unique_ptr<test::MadeUpOutput> make_output(std::int64_t delay) {
        return std::make_unique<test::MadeUpOutput>(
            std::nullopt,
            [delay](test::MadeUpDevice& device) { device.extra = delay; },
            std::string(),
            test::PlaysEngine{
                .render = [this](std::span<float> out) { m_core->mixer.render(out, m_held); },
                .timeline = &m_core->timeline()
            }
        );
    }

    // Finds when each click left the speaker, in what the device got; `given` is how much it had as the
    // movie ended.
    void find_clicks(Result& result, std::size_t given) {
        const std::vector<float>& got = m_output->device->got;
        std::size_t last = 0;

        for (std::size_t n = m_looked; n < got.size(); ++n) {
            // The first of a click: the one before was long ago.
            if (std::abs(got[n]) < 0.02f) {
                continue;
            }

            if (last == 0 || n - last > 4'800) {
                const double at = m_output->device->heard_ns(static_cast<std::int64_t>(n)) / 1e9;
                std::size_t nearest = 1;

                // It is the one whose flash is nearest.
                for (std::size_t s = 1; s < result.flashes.size(); ++s) {
                    if (std::abs(result.flashes[s] - at) < std::abs(result.flashes[nearest] - at)) {
                        nearest = s;
                    }
                }

                result.clicks[nearest] = at;
            }

            last = n;
        }

        result.silent_after = last > given ? static_cast<double>(last - given) / 48.0 : 0.0;
        m_looked = got.size();
    }

    std::unique_ptr<test::WholeCore> m_core = std::make_unique<test::WholeCore>(Filter::Clean);
    MovieFeed m_feed{
        m_core->mixer.movie(), m_core->timeline(), m_core->mixer.streams().heard()
    };  // The movie's sound.
    bool m_held = false;                           // The game stands.
    std::size_t m_looked = 0;                      // How much of what the device got was looked at.
    std::unique_ptr<test::MadeUpOutput> m_output;  // Last: it renders the core.
};

// Returns by how many ms the flashes and clicks of `result` are apart at most, from second `from` to `to`; and
// checks that there are all.
double apart(const Result& result, std::size_t from, std::size_t to) {
    double most = 0.0;

    for (std::size_t s = from; s < to; ++s) {
        CHECK(result.clicks[s] > 0.0 && result.flashes[s] > 0.0);
        most = std::max(most, std::abs(result.clicks[s] - result.flashes[s]) * 1000.0);
    }

    return most;
}

// The plan's check: within 20 ms at each delay, for both kinds of game.
void at_each_delay() {
    for (const auto& [ticks, fps] : {std::pair{60, 30'000.0 / 1001.0}, std::pair{50, 25.0}}) {
        for (const std::int64_t ms : {0, 60, 250}) {
            const Movie movie{.ticks = ticks, .fps = fps, .delay = ms * 48};
            const Result result = Player(movie.delay).play(movie);
            const double most = apart(result, 1, 12);

            std::printf(
                "%d blanks, a device %3lld ms late: flash and click %4.1f ms apart at most\n",
                ticks,
                static_cast<long long>(ms),
                most
            );
            CHECK(most <= 20.0 && !result.went_back);
            // To the end of its sound, and no longer than it is.
            CHECK(std::abs(result.ended - result.began - 12.0) < 0.4);
        }
    }
}

// The last sample is heard, and nothing of one that is skipped.
void to_the_end_or_not() {
    Player player(60 * 48);
    const Movie movie{.seconds = 5};
    const Result whole = player.play(movie);

    CHECK(apart(whole, 1, 5) <= 20.0);

    // In the middle of its second click, whose reserve is a tenth of a second and more.
    const Result skipped = player.play(movie, 2.08);

    std::printf("skipped: %.1f ms of sound after it\n", skipped.silent_after);
    CHECK(skipped.silent_after < 25.0);

    // The next begins at its beginning.
    const Result next = player.play(movie);

    CHECK(apart(next, 1, 5) <= 20.0 && !next.went_back);
}

// The device goes for three seconds and comes back with another delay: the movie goes on, and is in step again
// without a jump.
void without_a_device() {
    const Movie movie{.seconds = 25, .each = [](double at, test::MadeUpOutput& output) {
                          output.device->broken = at > 4.0 && at < 7.0;
                          output.device->is_lost =
                              output.device->is_lost || (at > 4.0 && at < 4.05);

                          if (at > 5.0) {
                              output.device->extra = 200 * 48;
                          }
                      }};
    const Result result = Player(20 * 48).play(movie);
    double fastest = 0.0;

    // Second by second no picture came sooner or later than a tenth.
    for (std::size_t s = 2; s < 25; ++s) {
        CHECK(result.flashes[s] > 0.0);
        fastest = std::max(fastest, std::abs(result.flashes[s] - result.flashes[s - 1] - 1.0));
    }

    std::printf(
        "no device for a while: a second of the picture is off by %.0f ms at most, then %.1f ms "
        "apart\n",
        fastest * 1000.0,
        apart(result, 14, 25)
    );
    CHECK(fastest <= 0.14 && !result.went_back && apart(result, 14, 25) <= 20.0);
}

// A picture that is slow for once, and one that is always; and a game that stands under its movie.
void slow_pictures() {
    const Result hitch =
        Player(60 * 48).play({.pass = [](int blank) { return blank == 200 ? 0.12 : 1.0 / 60.0; }});

    CHECK(apart(hitch, 1, 12) <= 20.0);
    const Result slow = Player(60 * 48).play({.pass = [](int) { return 1.0 / 30.0; }});

    // It is shown 33 ms at a time.
    CHECK(apart(slow, 1, 12) <= 40.0);
    const Result held = Player(60 * 48).play({.held = [](double at) { return at > 3.0; }});

    CHECK(apart(held, 1, 12) <= 20.0);
}

// What is heard is smoothed: a word that jumps moves it by a tenth of its pace.
void a_smooth_delay() {
    HeardDelay delay;

    CHECK(delay.frame_at(kSecond, 1000.0) == 1000.0);
    CHECK(std::abs(delay.frame_at(2 * kSecond, 49'000.0) - 49'000.0) < 1e-3);
    // It is 9,600 frames further behind now, 200 ms: a second later it has gone half the way.
    CHECK(std::abs(delay.frame_at(3 * kSecond, 97'000.0 - 9'600.0) - (97'000.0 - 4'800.0)) < 1e-3);
    CHECK(std::abs(delay.frame_at(4 * kSecond, std::nullopt) - (145'000.0 - 4'800.0)) < 1e-3);
}

}  // namespace

int main() {
    a_smooth_delay();
    at_each_delay();
    to_the_end_or_not();
    without_a_device();
    slow_pictures();

    return test::result();
}
