// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The reverb (taunter/effects/reverb.h) and the limiter (taunter/mix/limiter.h): both by their numbers and by what they
// promise. And the way of a reverb from the game's thread to the mixer and back, also when the mixer stands still.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <random>
#include <span>
#include <utility>
#include <vector>

#include "taunter/control/registry.h"
#include "taunter/effects/reverb.h"
#include "taunter/effects/reverb_network.h"
#include "taunter/mix/limiter.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/realtime_guard.h"
#include "tests/taunter/record.h"
#include "tests/taunter/stand_in_mixer.h"

using namespace openrac;
using namespace openrac::taunter;
using test::sounds::BankSound;

namespace {

// ---- The reverb ----

// Checks thousands of changes at any moment, in blocks of any length, with numbers past what there is, on every type: what
// comes of them is held by how loud it is.
void any_change_at_any_moment() {
    std::mt19937 random(2);
    test::Record record;

    for (std::int32_t type = 1; type < 10; ++type) {
        const std::unique_ptr<Reverb> reverb = Reverb::make(type, 40);

        reverb->set(0x4000, 90);

        for (int n = 0; n < 700; ++n) {
            const auto depth = static_cast<std::int32_t>(random() % 0xA000) - 0x1000;

            if (const std::uint32_t what = random() % 10; what < 2) {
                reverb->set(depth, static_cast<std::int32_t>(random() % 128));
            } else if (what < 5) {
                reverb->glide(depth, static_cast<std::int32_t>(random() % 100) - 5);
            }

            for (std::uint32_t blocks = random() % 8; blocks > 0; --blocks) {
                const bool silence = random() % 3 == 0;
                std::vector<float> send((1 + random() % 200) * 2);
                std::vector<float> out(send.size());

                for (float& sample : send) {
                    sample = static_cast<float>(random() % 2001) / 1000.0f - 1.0f;
                }

                {
                    const test::RealtimeGuard guard;

                    reverb->add_to(silence ? std::span<float>() : std::span(send), out);
                }

                CHECK(std::ranges::all_of(out, [](float sample) {
                    return std::abs(sample) < 8.0f;
                }));
                record.heard(out);
            }
        }

        record.part();
    }

    CHECK(record.is(
        0xCBF2'9CE4'8422'2325,
        {0.164901, 0.220999, 0.211005, 0.205238, 0.171749, 0.246442, 0.213737, 0.221674, 0.255111}
    ));
    CHECK(Reverb::make(0, 40) == nullptr && Reverb::make(10, 40) == nullptr);
}

// The console's reverb of the type Hall as its description has it, word for word: a memory that moves on by a sample,
// and sums in its order. Slow, and with nothing in common with the engine's. At 24 kHz.
class PlainHall {
public:
    // Returns the next frame.
    std::array<double, 2> run(double left, double right) {
        // Places are in steps of four samples, volumes in 32,768ths.
        const auto cell = [&](int place) -> double& {
            return m_memory[static_cast<std::size_t>(place)];
        };
        const auto reflect = [&](int to, int from, double in) {
            const double before = cell(to * 4 - 1);

            cell(to * 4) =
                (in + cell(from * 4) * (-16'384 / 32768.0) - before) * (24'576 / 32768.0) + before;
        };

        // Its input volumes are -1.
        reflect(0x15BA, 0x11C0, -left);
        reflect(0x11BB, 0x0DC3, -right);
        reflect(0x0DC0, 0x09C2, -left);
        reflect(0x09C1, 0x05C1, -right);
        const std::array<double, 2> out{
            blur(
                cell(0x14C2 * 4),
                cell(0x11BC * 4),
                cell(0x0BC4 * 4),
                cell(0x0A00 * 4),
                0x05C0,
                0x0274
            ),
            blur(
                cell(0x10BD * 4),
                cell(0x0DC1 * 4),
                cell(0x07C1 * 4),
                cell(0x06CD * 4),
                0x041A,
                0x013A
            )
        };

        // Everything is a sample older: one place nearer to 0.
        std::ranges::rotate(m_memory, m_memory.begin() + 1);

        return out;
    }

private:
    // Returns a side's sum of the four taps, through its two all-passes.
    double blur(double a, double b, double c, double d, int first, int second) {
        double x = (a * 20'480 + b * 19'456 - c * 18'432 - d * 17'408) / 32768.0;

        for (const auto& [at, length, volume] :
             {std::array{first, 0x01A5, 24'576}, std::array{second, 0x0139, 23'552}}) {
            const double gain = volume / 32768.0;
            const double before = m_memory[static_cast<std::size_t>((at - length) * 4)];

            x -= gain * before;
            m_memory[static_cast<std::size_t>(at * 4)] = x;
            x = x * gain + before;
        }

        return x;
    }

    std::vector<double> m_memory = std::vector<double>(0x15BC * 4);  // Place 0 is the oldest.
};

// Checks the console's network against that, on noise of which one side has more; and that a type ends.
void the_console_s_network() {
    // The filters to 24 kHz and back delay by 39 frames, and leave what is far below 12 kHz as it is.
    constexpr std::size_t kLate = 39;
    constexpr std::size_t kFrames = 24'000;
    PlainHall plain;
    ReverbNetwork network(5, 0);
    std::mt19937 random(5);
    std::vector<std::array<float, 2>> made;
    std::vector<std::array<double, 2>> wanted;
    // Low-passed twice at 150 Hz: hardly anything is left from 12 kHz on.
    std::array<std::array<double, 2>, 2> slow{};

    // Half a second at 48 kHz of low noise, then the tail.
    for (std::size_t n = 0; n < kFrames * 2; ++n) {
        const double loud = n < kFrames ? 1.0 : 0.0;

        for (std::size_t s = 0; s < 2; ++s) {
            const double noise = (static_cast<double>(random() % 2001) / 1000.0 - 1.0) * loud;

            slow[0][s] += (noise * (s == 0 ? 2.0 : 1.0) - slow[0][s]) * 0.02;
            slow[1][s] += (slow[0][s] - slow[1][s]) * 0.02;
        }

        const auto& [left, right] = slow[1];

        made.push_back(network.run({static_cast<float>(left), static_cast<float>(right)}));

        // Every other frame.
        if (n % 2 == 0) {
            wanted.push_back(plain.run(left, right));
        }
    }

    double error = 0.0;
    double power = 0.0;

    for (std::size_t n = 0; n + kLate / 2 < wanted.size(); ++n) {
        for (std::size_t s = 0; s < 2; ++s) {
            const double off = static_cast<double>(made[n * 2 + kLate][s]) - wanted[n][s];

            error += off * off;
            power += wanted[n][s] * wanted[n][s];
        }
    }

    std::printf("the network is %.0f dB from its description\n", 10.0 * std::log10(error / power));
    CHECK(power > 0.01 && error < power * 1e-4);
}

// Checks that the sides never meet, and that the loudest type stays within what the console can hold.
void the_sides_never_meet() {
    ReverbNetwork network(9, 0);
    std::mt19937 random(6);
    float most = 0.0f;

    for (int n = 0; n < 48'000; ++n) {
        const std::array<float, 2> out =
            network.run({static_cast<float>(random() % 2001) / 1000.0f - 1.0f, 0.0f});

        most = std::max(most, std::abs(out[0]));
        CHECK(out[1] == 0.0f);
    }

    // The way back to 48 kHz goes over it a little, as any filter does.
    CHECK(most > 0.5f && most < 1.6f);
}

// Checks each type's decay and loudness against what its description gives (docs/taunter/PROGRESS.md, T6.2).
void every_type_s_decay() {
    // Seconds to -60 dB, from the fall between -5 and -25, and what is left of a single frame, in dB.
    constexpr std::array<std::array<double, 2>, 9> kWanted{{
        {0.70, -5.2},
        {0.81, -0.7},
        {0.85, -2.3},
        {1.97, -1.6},
        {1.96, -3.5},
        {3.94, -0.1},
        {0.99, -2.7},
        {0.0, -3.7},
        {1.45, 4.0},
    }};

    for (std::int32_t type = 1; type < 10; ++type) {
        ReverbNetwork network(type, 20);
        std::vector<double> left(48'000 * 6 + 1);

        if (type >= 7 && type <= 8) {
            network.set_feedback(type == 7 ? 60 : 0);
        }

        for (std::size_t n = 0; n + 1 < left.size(); ++n) {
            const std::array<float, 2> out =
                network.run(n == 0 ? std::array{1.0f, 1.0f} : std::array<float, 2>{});

            left[n] = static_cast<double>(out[0]) * static_cast<double>(out[0])
                      + static_cast<double>(out[1]) * static_cast<double>(out[1]);
        }

        // What is still to come.
        for (std::size_t n = left.size() - 1; n-- > 0;) {
            left[n] += left[n + 1];
        }

        const auto reaches = [&](double decibels) {
            const double level = left[0] * std::pow(10.0, decibels / 10.0);

            return static_cast<double>(
                std::ranges::find_if(left, [&](double x) { return x <= level; }) - left.begin()
            );
        };
        const auto [seconds, loud] = kWanted[static_cast<std::size_t>(type - 1)];
        const double fall = (reaches(-25.0) - reaches(-5.0)) / 48'000.0 * 3.0;

        CHECK(std::abs(fall - seconds) <= 0.01 + seconds * 0.01);
        CHECK(std::abs(10.0 * std::log10(left[0] / 2.0) - loud) <= 0.1);
    }
}

// ---- The limiter ----

// Checks the limiter that does not look ahead: below the ceiling nothing changes; a loud sum is brought under it, both sides
// alike, at once; and it recovers.
void the_limiter_that_does_not_wait() {
    std::vector<float> quiet{0.5f, -0.5f, 0.25f, 0.0f};
    Limiter limiter(0);

    limiter.process(quiet);
    CHECK((quiet == std::vector<float>{0.5f, -0.5f, 0.25f, 0.0f}));
    std::vector<float> loud(std::size_t{2} * 4800);

    for (std::size_t n = 0; n < loud.size(); n += 2) {
        loud[n] = 3.0f;
        loud[n + 1] = 1.5f;
    }

    limiter.process(loud);
    CHECK(std::ranges::all_of(loud, [](float sample) {
        return sample <= Limiter::kCeiling + 1e-6f;
    }));
    CHECK(std::abs(loud[0] / loud[1] - 2.0f) < 1e-4f);
    const Limiter::Taken taken = limiter.take();

    CHECK(taken.limited == 4800 && taken.lowest < 0.34f);
    std::vector<float> after(std::size_t{2} * 48'000, 0.5f);

    limiter.process(after);
    CHECK(after.back() > 0.49f);
    std::vector<std::int16_t> out(2);

    // Not limited, it is held to what 16 bits have.
    to_int16(std::vector<float>{1.0f, -1.5f}, out);
    CHECK(out[0] == 32'767 && out[1] == -32'768);
}

// Checks the limiter that looks ahead on the same noise: what is quiet comes out as it went in, 48 frames
// later; nothing passes the ceiling; and the gain never jumps, however sudden the peak.
void the_limiter_looks_ahead() {
    std::mt19937 random(4);
    Limiter limiter;
    std::vector<float> in;
    std::vector<float> out;
    std::vector<bool> loud;

    // Long quiet stretches, each after a loud one.
    for (int n = 0; n < 3000; ++n) {
        const bool is_loud = n % 300 < 20;
        std::vector<float> block((1 + random() % 500) * 2);

        for (float& sample : block) {
            sample =
                (static_cast<float>(random() % 2001) / 1000.0f - 1.0f) * (is_loud ? 6.0f : 0.9f);
        }

        in.insert(in.end(), block.begin(), block.end());
        loud.insert(loud.end(), block.size() / 2, is_loud);
        {
            const test::RealtimeGuard guard;

            limiter.process(block);
        }
        out.insert(out.end(), block.begin(), block.end());
    }

    float highest = 0.0f;
    float jump = 0.0f;
    // It begins with a loud stretch: the first frame comes out turned down already.
    float last_gain = 0.0f;
    std::size_t changed = 0;
    std::size_t since_loud = 0;
    std::size_t quiet = 0;

    // Each frame that came out against the one that went in.
    for (std::size_t n = kLookAhead; n < out.size() / 2; ++n) {
        const std::size_t from = (n - kLookAhead) * 2;

        highest = std::max({highest, std::abs(out[n * 2]), std::abs(out[n * 2 + 1])});
        since_loud = loud[n] || loud[n - kLookAhead] ? 0 : since_loud + 1;

        // A second after the last loud one the gain is back for good.
        if (since_loud > 48'000) {
            ++quiet;
            changed += out[n * 2] != in[from] || out[n * 2 + 1] != in[from + 1] ? 1 : 0;
        }

        // The gain can be read where there is something to read it by.
        if (std::abs(in[from]) > 0.05f) {
            const float gain = out[n * 2] / in[from];

            // It may have moved on for a few frames since the last reading.
            jump = std::max(jump, last_gain - gain);
            last_gain = gain;
        }
    }

    CHECK(highest <= Limiter::kCeiling + 1e-5f && highest > Limiter::kCeiling - 0.01f);
    CHECK(changed == 0 && quiet > 100'000);
    // All the way down would be 1; in a line over 48 frames it is a 48th a frame, and a reading misses a
    // few frames at most.
    CHECK(jump < 0.15f);
}

// Checks a single peak in the middle of a level tone: the gain goes down in a line over the 48 frames
// before it, is there at the peak and comes back slowly. Without the look-ahead it falls at once.
void the_limiter_is_down_in_time() {
    constexpr std::size_t kAt = 1000;
    constexpr float kLevel = 0.5f;
    constexpr float kPeak = 3.92f;
    std::vector<float> ahead(6000, kLevel);

    ahead[kAt * 2] = kPeak;
    std::vector<float> at_once = ahead;

    Limiter().process(ahead);
    Limiter(0).process(at_once);
    const std::size_t out = kAt + kLookAhead;
    const auto gain = [&](std::size_t frame) {
        return ahead[frame * 2 + 1] / kLevel;
    };

    // A quarter is what the peak needs. A 48th of the way is done with the frame at which it went in.
    CHECK(std::abs(ahead[out * 2] - Limiter::kCeiling) < 1e-4f);
    CHECK(gain(kAt - 1) == 1.0f && std::abs(gain(out) - 0.25f) < 1e-3f);
    CHECK(std::abs(gain(kAt + kLookAhead / 2 - 1) - 0.625f) < 1e-3f);
    CHECK(gain(out + 48) < 0.3f && gain(2900) > 0.5f);
    CHECK(at_once[kAt * 2 - 1] == kLevel && at_once[kAt * 2 + 1] < kLevel * 0.26f);
}

// ---- The way there and back ----

// The core, with a sound for the reverb.
struct Core {
    Core() {
        constexpr std::array<BankSound, 1> kSounds{BankSound{.reverb = true}};

        bank = registry.add_bank(test::make_playable_bank(test::sounds::make_bank(kSounds)));
    }

    // Lets the mixer mix `quanta` quanta, the game a tick after each. Returns the mix.
    std::vector<float> mix(std::size_t quanta) {
        std::vector<float> out(quanta * 480);

        // One at a time.
        for (std::size_t n = 0; n < quanta; ++n) {
            mixer.render(std::span(out).subspan(n * 480, 480));
            registry.tick();
        }

        return out;
    }

    CommandLanes lanes;                       // To the mixer.
    EventQueue events;                        // And back.
    test::StandInMixer mixer{lanes, events};  // Watched.
    Registry registry{lanes, events};         // The game thread's.
    std::uint32_t bank = 0;                   // The bank's handle.
};

// The quanta after which a tail that was replaced is over, with some to spare.
constexpr std::size_t kFade = 50;

// Checks that a reverb that was replaced comes back and is freed: one at most is out, beside the
// bank.
void a_reverb_comes_back() {
    const auto core = std::make_unique<Core>();

    // Every type, off among them. The one before fades out first.
    for (std::int32_t n = 0; n < 100; ++n) {
        core->registry.set_reverb(n % 10, 0x4000, 20, 20);
        core->registry.set_reverb(n % 10, 0x5000, 20, 30);
        core->mix(kFade);
        CHECK(core->registry.lent() == (n % 10 == 0 ? 1u : 2u));
    }

    // A save state starts afresh with the one that is set.
    std::vector<std::uint8_t> state(kSnapshotBytes);

    CHECK(core->registry.save_snapshot(state));
    CHECK(core->registry.load_snapshot(state, test::make_playable_bank));
    core->mix(kFade);
    CHECK(core->registry.lent() == 2);
    // Starting afresh by itself leaves the mixer with nothing.
    core->lanes.lane(LaneId::Game).send(Reset{9});
    core->mix(kFade);
    CHECK(core->registry.lent() == 0);
}

// Returns a mix of a sound and its reverb of type 5, then `later` of it with type 1, or none for 0, and the second type
// `again` 50 ms on when it is not 0. The sound is cut before the change.
std::vector<float> a_change(std::int32_t later, std::int32_t again) {
    const auto lanes = std::make_unique<CommandLanes>();
    const auto events = std::make_unique<EventQueue>();
    const auto mixer =
        std::make_unique<test::StandInMixer>(*lanes, *events, test::kOneBus, Filter::Clean);
    const auto registry = std::make_unique<Registry>(*lanes, *events);
    constexpr std::array<BankSound, 1> kSounds{BankSound{.reverb = true}};
    const std::uint32_t bank =
        registry->add_bank(test::make_playable_bank(test::sounds::make_bank(kSounds)));
    std::vector<float> out;
    const auto mix = [&](std::size_t quanta) {
        for (std::size_t n = 0; n < quanta; ++n) {
            out.resize(out.size() + 480);
            mixer->render(std::span(out).last(480));
            registry->tick();
        }
    };

    registry->set_reverb(5, 0x7FFF, 0, 0);
    CHECK(registry->play(bank, 0, {0x400, -1, 0, 0}) != 0);
    mix(200);
    registry->stop_all();
    mix(4);
    out.clear();
    registry->set_reverb(later, 0x7FFF, 0, 0);
    mix(10);

    if (again != 0) {
        registry->set_reverb(again, 0x7FFF, 0, 0);
    }

    mix(90);
    // Both that went have come back: the bank and the last one are left.
    CHECK(registry->lent() == (later == 0 && again == 0 ? 1u : 2u));

    return out;
}

// Checks that a tail goes on under the next reverb, and goes in a quarter of a second; also when a third comes.
void a_tail_fades_under_the_next() {
    for (const auto& [later, again] :
         {std::pair{1, 0}, std::pair{0, 0}, std::pair{2, 3}, std::pair{5, 0}}) {
        const std::vector<float> out = a_change(later, again);
        const auto loudest = [&](std::size_t from, std::size_t to) {
            float most = 0.0f;

            for (std::size_t n = from * 2; n < to * 2; ++n) {
                most = std::max(most, std::abs(out[n]));
            }

            return most;
        };

        // The sound is over, so all that is heard is the tail of the first.
        CHECK(loudest(0, 480) > 0.01f);

        if (later == 5) {
            // The same type is no change.
            CHECK(loudest(12'500, 13'500) > 0.0f);
        } else {
            CHECK(loudest(1'200, 2'000) > 0.0f);
            CHECK(loudest(12'500, 24'000) == 0.0f);
        }
    }
}

// Checks a mixer that stands still while the game changes the reverb for hours: few reverbs are
// out, the banks still find room, and once it mixes it has the reverb that was set last.
void a_mixer_that_stands_still() {
    const auto core = std::make_unique<Core>();
    const auto fresh = std::make_unique<Core>();
    Registry& registry = core->registry;
    std::size_t most = 0;

    // Some with room in the lane, and far more without.
    for (std::int32_t n = 0; n < 20'000; ++n) {
        registry.set_reverb(n % 10, n, n % 128, n % 128);
        registry.glide_reverb(n / 2, 5);
        registry.set_group_volume(static_cast<std::size_t>(n % 16), n % 0x400);
        registry.tick();
        most = std::max(most, registry.lent());
    }

    CHECK(most <= kMostReverbs + 1);

    // Everything as in a core that was only told the last of it.
    for (std::size_t group = 0; group < kVolumeGroups; ++group) {
        registry.set_group_volume(group, 0x400);
    }

    registry.set_reverb(5, 0x3000, 7, 7);
    fresh->registry.set_reverb(5, 0x3000, 7, 7);
    core->mix(kFade);
    fresh->mix(kFade);
    CHECK(registry.waiting() == 0 && registry.lent() == 2);
    CHECK(registry.play(core->bank, 0, {0x400, -1, 0, 0}) != 0);
    CHECK(fresh->registry.play(fresh->bank, 0, {0x400, -1, 0, 0}) != 0);
    CHECK(core->mix(200) == fresh->mix(200));
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    any_change_at_any_moment();
    the_console_s_network();
    the_sides_never_meet();
    every_type_s_decay();
    the_limiter_that_does_not_wait();
    the_limiter_looks_ahead();
    the_limiter_is_down_in_time();
    a_reverb_comes_back();
    a_tail_fades_under_the_next();
    a_mixer_that_stands_still();

    return test::result();
}
