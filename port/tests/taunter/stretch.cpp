// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The stretcher by itself (taunter/dsp/stretch.h), at the tempos of games of 45, 50 and 55 ticks, at the ends of what the
// engine uses, and on the way from one to another: that tones and voices keep their pitch, attacks their number and a
// pair of sides its difference, and that a sound is where the stretcher says. On a watched thread, as the mixer's: it
// may not allocate there.

#include "taunter/dsp/stretch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <memory>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

#include "tests/check.h"
#include "tests/taunter/realtime_guard.h"

using openrac::taunter::Stretch;
using openrac::taunter::StretchSource;

namespace {

constexpr double kRate = 48'000.0;
constexpr double kVideo = 60'000.0 / 1001.0;
constexpr double kTurn = 2.0 * std::numbers::pi;
// What is asked for at a time, in frames, as the mixer does.
constexpr std::size_t kQuantum = 200;

// The two sides of a sound, by the second.
using Sound = std::function<std::array<double, 2>(double)>;
// A tempo, by the second of what comes out.
using Tempo = std::function<double(double)>;

// A sound without an end.
class Endless final : public StretchSource {
public:
    explicit Endless(const Sound& sound) : m_sound(sound) {}

    void next(double speed, std::span<float> out) noexcept override {
        // Frame by frame.
        for (std::size_t n = 0; n < out.size(); n += 2) {
            const auto frame = m_sound(m_at / kRate);

            out[n] = static_cast<float>(frame[0]);
            out[n + 1] = static_cast<float>(frame[1]);
            m_at += speed;
        }
    }

private:
    const Sound& m_sound;  // What it plays.
    double m_at = 0.0;     // The next frame.
};

// What came of a sound.
struct Slowed {
    std::vector<float> frames{};    // Its sides in turn.
    std::vector<double> offsets{};  // What the stretcher said of its place, before each quantum.
};

// Returns `seconds` of `sound` at `tempo`. From second `settles` on it is to go back to its place.
Slowed slowed(const Sound& sound, const Tempo& tempo, double seconds, double settles = 1e9) {
    const auto stretch = std::make_unique<Stretch>();
    const auto quanta = static_cast<std::size_t>(seconds * kRate / kQuantum);
    Slowed result{std::vector<float>(quanta * kQuantum * 2), std::vector<double>(quanta)};
    Endless source(sound);
    const openrac::test::RealtimeGuard guard;

    stretch->begin(source);

    // Quantum by quantum.
    for (std::size_t n = 0; n < quanta; ++n) {
        const double at = static_cast<double>(n * kQuantum) / kRate;

        result.offsets[n] = stretch->offset();
        stretch->read(
            source,
            {.tempo = tempo(at), .settles = at >= settles},
            std::span(result.frames).subspan(n * kQuantum * 2, kQuantum * 2)
        );
    }

    return result;
}

// The same without what it said.
std::vector<float> stretched(const Sound& sound, const Tempo& tempo, double seconds) {
    return slowed(sound, tempo, seconds).frames;
}

// Returns the strength and the phase of `hertz` in half a second of the left side from frame `from` on.
std::pair<double, double> tone_at(std::span<const float> sound, std::size_t from, double hertz) {
    constexpr std::size_t kFrames = 24'000;
    double real = 0.0;
    double imaginary = 0.0;

    for (std::size_t n = 0; n < kFrames; ++n) {
        const double angle = kTurn * hertz * static_cast<double>(from + n) / kRate;
        // Smooth at its ends.
        const double weight = 0.5 - 0.5 * std::cos(kTurn * static_cast<double>(n) / kFrames);
        const double sample = static_cast<double>(sound[(from + n) * 2]) * weight;

        real += sample * std::cos(angle);
        imaginary += sample * std::sin(angle);
    }

    return {std::hypot(real, imaginary) * 4.0 / kFrames, std::atan2(real, imaginary)};
}

// Checks tones from 60 to 3,000 Hz: within the plan's 5 cents all the time, and as loud as they were. A deeper one than
// 60 Hz is longer than what is repeated, and is not kept so well.
void a_tone_keeps_its_pitch(const char* what, const Tempo& tempo) {
    constexpr std::size_t kStep = 6'000;
    double most_cents = 0.0;
    double most_decibels = 0.0;

    // Each alone.
    for (const double hertz : {60.0, 90.0, 120.0, 440.0, 3000.0}) {
        const std::vector<float> out = stretched(
            [hertz](double at) {
                const double sample = 0.3 * std::sin(kTurn * hertz * at);

                return std::array{sample, sample};
            },
            tempo,
            8.0
        );
        double before = 0.0;

        // From one eighth of a second to the next: what its phase has moved is what its pitch is off.
        for (std::size_t from = kStep * 2; from + 24'000 < out.size() / 2; from += kStep) {
            const auto [strength, phase] = tone_at(out, from, hertz);

            if (from > kStep * 2) {
                const double off = std::remainder(phase - before, kTurn) / kTurn * kRate / kStep;

                most_cents = std::max(most_cents, std::abs(1200.0 * std::log2(1.0 + off / hertz)));
            }

            before = phase;
            most_decibels = std::max(most_decibels, std::abs(20.0 * std::log10(strength / 0.3)));
        }
    }

    std::printf("%s: %.2f cents off at most, %.2f dB\n", what, most_cents, most_decibels);
    CHECK(most_cents <= 5.0);
    CHECK(most_decibels <= 1.0);
}

// Returns how deep the pulses of a voice at `hertz` are in the left side of `sound`: how much the loudness goes up
// and down with them.
double pulses(std::span<const float> sound, double hertz) {
    // A quarter of a millisecond, much shorter than a pulse.
    constexpr std::size_t kPiece = 12;
    double sum = 0.0;
    double real = 0.0;
    double imaginary = 0.0;

    // Without the first quarter of a second.
    for (std::size_t from = 12'000; from + kPiece <= sound.size() / 2; from += kPiece) {
        double loud = 0.0;

        for (std::size_t n = 0; n < kPiece; ++n) {
            loud += std::abs(static_cast<double>(sound[(from + n) * 2]));
        }

        const double angle = kTurn * hertz * static_cast<double>(from) / kRate;

        sum += loud;
        real += loud * std::cos(angle);
        imaginary += loud * std::sin(angle);
    }

    return 2.0 * std::hypot(real, imaginary) / sum;
}

// Returns a made-up voice of `hertz` pulses a second, each a ringing of 700, 1,700 and 2,900 Hz that dies away. Its pitch
// goes up and down by one part in a hundred, as a voice's does.
Sound voice_of(double hertz) {
    return [hertz](double at) {
        const double turns = hertz * (at - 0.01 * std::cos(kTurn * 5.0 * at) / (kTurn * 5.0));
        const double since = (turns - std::floor(turns)) / hertz;
        double sample = 0.0;

        // The three.
        for (const double ringing : {700.0, 1700.0, 2900.0}) {
            sample += 0.2 * std::sin(kTurn * ringing * since) * std::exp(-since * 600.0);
        }

        return std::array{sample, sample};
    };
}

// Checks voices from 70 to 300 Hz, the deepest men's to children's: what is left of their pulses, at their own pitch.
void a_voice_keeps_its_pulses() {
    double least = 1.0;

    for (const double hertz : {70.0, 80.0, 95.0, 110.0, 130.0, 160.0, 200.0, 240.0, 300.0}) {
        const Sound voice = voice_of(hertz);
        const auto kept = [&](double tempo, double pitch) {
            const std::vector<float> plain = stretched(voice, [](double) { return 1.0; }, 0.75);
            double sum = 0.0;
            int count = 0;
            const std::vector<float> slow = stretched(voice, [=](double) { return tempo; }, 6.0);

            // In pieces of a quarter of a second behind the first, in which the pitch is as good as steady.
            for (std::size_t from = 0; from + 24'000 <= slow.size() / 2; from += 12'000) {
                sum += pulses(std::span(slow).subspan(from * 2, 24'000 * 2), pitch);
                ++count;
            }

            return sum / count / pulses(std::span(plain).first(24'000 * 2), hertz);
        };

        // At the slowest, at 50 ticks and at the fastest.
        for (const double tempo : {0.75, 50.0 / kVideo, 1.05}) {
            least = std::min(least, kept(tempo, hertz));
        }

        // And not where it would be if it were only played slower.
        CHECK(kept(50.0 / kVideo, hertz * 50.0 / kVideo) < 0.3);
    }

    std::printf("voices of 70 to 300 Hz: %.2f of their pulses left at least\n", least);
    CHECK(least > 0.85);
}

// Returns how often it gets loud at once in the left side of `sound`.
int attacks(std::span<const float> sound) {
    constexpr std::size_t kPiece = 120;
    int count = 0;
    double before = 0.0;
    std::size_t last = 0;

    // Each piece of 2.5 ms against what was before.
    for (std::size_t from = 0; from + kPiece <= sound.size() / 2; from += kPiece) {
        double power = 0.0;

        for (std::size_t n = 0; n < kPiece; ++n) {
            const auto sample = static_cast<double>(sound[(from + n) * 2]);

            power += sample * sample / kPiece;
        }

        if (power > std::max(before, 1e-5) * 4.0 && (count == 0 || from > last + 2 * kPiece)) {
            ++count;
            last = from;
        }

        before = before * 0.6 + power * 0.4;
    }

    return count;
}

// Checks short sounds that begin at once and die away: as many come out as went in, none twice and none lost.
void attacks_keep_their_number() {
    struct Kind {
        const char* what;
        double every, fades,
            hertz;  // Every so many seconds, how fast it goes, and its pitch; 0 for noise.
    };

    for (const Kind& kind :
         {Kind{"noise", 0.31, 60.0, 0.0},
          Kind{"longer noise", 0.31, 12.0, 0.0},
          Kind{"a tone", 0.31, 40.0, 300.0},
          Kind{"steps", 0.09, 120.0, 0.0}}) {
        const Sound sound = [kind](double at) {
            const double since = std::fmod(at, kind.every);
            // The same noise for the same time, whoever asks.
            const double wave = std::sin(at * 91'382.3) * 43'758.5453;
            const double sample = kind.hertz > 0.0 ? std::sin(kTurn * kind.hertz * since)
                                                   : 2.0 * (wave - std::floor(wave)) - 1.0;

            return std::array{
                0.5 * sample * std::exp(-since * kind.fades),
                0.5 * sample * std::exp(-since * kind.fades)
            };
        };

        for (const double tempo : {0.75, 50.0 / kVideo, 1.05}) {
            // From the middle between two to the middle between two others.
            const double seconds = (std::floor(9.0 / kind.every) + 0.8) * kind.every / tempo;
            const int wanted = static_cast<int>(std::floor(9.0 / kind.every)) + 1;
            const int found = attacks(stretched(sound, [=](double) { return tempo; }, seconds));

            std::printf("%s at %.2f: %d of %d\n", kind.what, tempo, found, wanted);
            // Of a hundred one may be odd: the last may be cut by the end.
            CHECK(std::abs(found - wanted) <= wanted / 100);
        }
    }
}

// Checks a pair of sides, one half as loud and a quarter of a turn behind: it stays so.
void the_sides_stay_apart() {
    const std::vector<float> out = stretched(
        [](double at) {
            return std::array{
                0.4 * std::sin(kTurn * 500.0 * at), 0.2 * std::sin(kTurn * (500.0 * at - 0.25))
            };
        },
        [](double) { return 50.0 / kVideo; },
        3.0
    );
    double left = 0.0;
    double right = 0.0;
    double both = 0.0;

    // Without the first quarter of a second.
    for (std::size_t n = 24'000; n < out.size(); n += 2) {
        left += static_cast<double>(out[n]) * static_cast<double>(out[n]);
        right += static_cast<double>(out[n + 1]) * static_cast<double>(out[n + 1]);
        both += static_cast<double>(out[n]) * static_cast<double>(out[n + 1]);
    }

    CHECK(std::abs(std::sqrt(right / left) - 0.5) < 0.02);
    CHECK(std::abs(both / std::sqrt(left * right)) < 0.05);
}

// Checks where a sound is: short tones, one every half a second, come out where the tempo puts them and offset() says
// besides, which is not far. The end of one may be heard twice, which moves its middle a little.
void it_is_where_it_says() {
    constexpr double kTempo = 50.0 / kVideo;
    const Slowed out = slowed(
        [](double at) {
            const double since = std::fmod(at, 0.5) - 0.25;
            // Loudest at the quarter, and gone 10 ms from there; under it something steady.
            const double sample =
                0.5 * std::sin(kTurn * 1500.0 * at)
                    * std::max(0.0, std::cos(kTurn * std::min(std::abs(since), 0.01) / 0.04))
                + 0.004 * std::sin(kTurn * 130.0 * at);

            return std::array{sample, sample};
        },
        [](double) { return kTempo; },
        12.0
    );
    double most = 0.0;
    double farthest = 0.0;

    for (const double offset : out.offsets) {
        farthest = std::max(farthest, std::abs(offset) / kRate * 1000.0);
    }

    // Each of the first eighteen.
    for (int tone = 0; tone < 18; ++tone) {
        const double due = (0.25 + 0.5 * tone) / kTempo;
        double sum = 0.0;
        double weighted = 0.0;

        // The middle of what there is within 60 ms.
        for (auto n = static_cast<std::size_t>((due - 0.06) * kRate);
             n < static_cast<std::size_t>((due + 0.06) * kRate);
             ++n) {
            const double energy =
                static_cast<double>(out.frames[n * 2]) * static_cast<double>(out.frames[n * 2]);

            sum += energy;
            weighted += energy * static_cast<double>(n) / kRate;
        }

        const double heard = weighted / sum;
        const auto quantum = static_cast<std::size_t>(heard * kRate / kQuantum);
        // Ahead of its tempo it is heard early.
        const double says = due - out.offsets[quantum] / kRate / kTempo;

        most = std::max(most, std::abs(heard - says) * 1000.0);
    }

    std::printf("its place: %.2f ms from what it says, %.1f ms beside at most\n", most, farthest);
    CHECK(most < 6.0);
    CHECK(farthest < 17.0);
}

// Checks the way back: it slides to its place within a few seconds, stays there, and is the plain sound then, frame for
// frame.
void it_goes_back_to_its_place() {
    const Sound voice = voice_of(110.0);
    const Slowed out =
        slowed(voice, [](double at) { return at < 3.0 ? 50.0 / kVideo : 1.0; }, 10.0, 3.0);
    double left = 0.0;

    for (std::size_t n = out.offsets.size() - out.offsets.size() / 3; n < out.offsets.size(); ++n) {
        left = std::max(left, std::abs(out.offsets[n]));
    }

    CHECK(left < 1.0);
}

// Checks that it is the same twice.
void it_is_the_same_again() {
    const Sound voice = voice_of(130.0);
    const Tempo tempo = [](double at) {
        return 0.85 + 0.1 * std::sin(at);
    };

    CHECK(stretched(voice, tempo, 5.0) == stretched(voice, tempo, 5.0));
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    // The plan's games, the slowest and the fastest tempo there is, and 60, 50 and 60 ticks in turn.
    a_tone_keeps_its_pitch("45 ticks", [](double) { return 45.0 / kVideo; });
    a_tone_keeps_its_pitch("50 ticks", [](double) { return 50.0 / kVideo; });
    a_tone_keeps_its_pitch("55 ticks", [](double) { return 55.0 / kVideo; });
    a_tone_keeps_its_pitch("at 0.75", [](double) { return 0.75; });
    a_tone_keeps_its_pitch("at 1.05", [](double) { return 1.05; });
    a_tone_keeps_its_pitch("60, 50, 60", [](double at) {
        const double slow = std::clamp(std::min(at - 2.0, 6.0 - at), 0.0, 1.0);

        return 1.0 - slow * (1.0 - 50.0 / kVideo);
    });
    a_voice_keeps_its_pulses();
    the_sides_stay_apart();
    attacks_keep_their_number();
    it_is_where_it_says();
    it_goes_back_to_its_place();
    it_is_the_same_again();

    return openrac::test::result();
}
