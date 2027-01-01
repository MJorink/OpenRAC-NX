// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The effects a player may turn on (taunter/effects/effect_table.cpp): first the rack, with made-up ones; then
// every row of the table, for what all of them have to do; then each by itself, in a function of its own.
//
// What all have to do: one that is off, or that has nothing to do, leaves the mix as it is, bit for bit, and so does
// one that was turned off once it has faded; and whatever the world is like, the mix has no number that is none, and
// is not louder than without it by more than a little. The time each takes is printed; run with "time" it is
// measured over ten seconds of the heaviest case, 48 voices.

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "taunter/dsp/sample.h"
#include "taunter/effects/effect.h"
#include "taunter/effects/effect_rack.h"
#include "taunter/mix/float_mode.h"
#include "taunter/mix/port_board.h"
#include "taunter/sequencer/volume.h"
#include "taunter/spatial/layout.h"
#include "taunter/streams/chat_player.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/realtime_guard.h"
#include "tests/taunter/whole_core.h"

using namespace openrac;
using namespace openrac::taunter;
using test::WholeCore;
using test::sounds::BankSound;

namespace {

constexpr std::size_t kBlock = 200;
constexpr std::size_t kRate = 48'000;

// ---- The rack ----

// Halves what it is given, by its amount, and adds a steady tenth of its own for a while after each block with one.
class MadeUpEffect final : public Effect {
public:
    // Makes one that `rings`, or has nothing of its own.
    explicit MadeUpEffect(bool rings) : m_rings(rings) {}

    void prepare(const EffectContext& context) override { m_starts.resize(context.channels); }

    void start(std::size_t channel) noexcept override { ++m_starts[channel]; }

    void process(const EffectBlock& block) noexcept override {
        ++calls;
        speech = block.speech.size();

        for (float& sample : block.samples) {
            sample *= 1.0f - block.amount / 2.0f;
        }

        m_own = m_rings && block.amount > 0.0f ? 10 : m_own;
    }

    void finish(std::span<float> out) noexcept override {
        for (float& sample : out) {
            sample += m_own > 0 ? 0.1f : 0.0f;
        }

        m_own -= m_own > 0 ? 1 : 0;
    }

    [[nodiscard]] bool resting() const noexcept override { return m_own == 0; }

    // NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): what the rack's own effects were asked.
    static inline int calls = 0;
    static inline std::size_t speech = 0;
    // NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

private:
    bool m_rings;
    std::vector<int> m_starts;
    int m_own = 0;
};

template <bool Rings>
std::unique_ptr<Effect> make_made_up() {
    return std::make_unique<MadeUpEffect>(Rings);
}

// Three, one a place: by the walls before a sound, all of the music, and by the water.
constexpr std::array<EffectRow, 3> kMadeUp{{
    {{.name = "sounds", .on_chat = true},
     &make_made_up<true>,
     EffectPlace::Sounds,
     [](const SoundFacts& facts) noexcept { return facts.spot.walls; }},
    {{.name = "music"},
     &make_made_up<false>,
     EffectPlace::Music,
     [](const SoundFacts&) noexcept { return 1.0f; }},
    {{.name = "world"},
     &make_made_up<false>,
     EffectPlace::World,
     [](const SoundFacts& facts) noexcept { return facts.world.underwater ? 1.0f : 0.0f; }},
}};

// What the rack does and leaves alone, as each effect goes on and off.
void rack() {
    EffectRack rack(kMadeUp, 4, false);
    std::array<float, kBlock * 2> frames{};
    const std::span<float> all(frames);

    const auto fill = [&] {
        frames.fill(1.0f);
    };

    // Off: nothing is called.
    MadeUpEffect::calls = 0;
    rack.begin(kBlock);
    CHECK(!rack.at(EffectPlace::Sounds) && !rack.at(EffectPlace::Music));
    CHECK(!rack.at(EffectPlace::World) && MadeUpEffect::calls == 0);

    // Each at its place, by its amount.
    rack.set_on(0b111);
    rack.set_world({.underwater = true});
    rack.begin(kBlock);
    CHECK(rack.at(EffectPlace::Sounds) && rack.at(EffectPlace::Music));
    CHECK(rack.at(EffectPlace::World));
    fill();
    rack.sound(1, SoundKind::Game, {.walls = 0.5f}, all);
    CHECK(frames[0] == 0.75f && frames.back() == 0.75f);
    fill();
    rack.music(all, std::span<const float>(frames).first(10), {1.0f, 1.0f});
    CHECK(frames[0] == 0.5f && MadeUpEffect::speech == 10);
    fill();
    std::array<float, kBlock * 6> around{};

    around.fill(1.0f);
    rack.world(all, around);
    CHECK(frames[0] == 0.5f && frames.back() == 0.5f);
    CHECK(around[0] == 0.5f && around.back() == 0.5f);

    // Its own tenth.
    frames.fill(0.0f);
    rack.finish_sounds(all);
    CHECK(std::abs(frames[0] - 0.1f) < 1e-6f);

    // Off again: it is run on with an amount of 0 until it is at rest and has faded, and then not at all.
    rack.set_on(0);
    int blocks = 0;

    for (rack.begin(kBlock); rack.at(EffectPlace::Sounds); rack.begin(kBlock)) {
        fill();
        rack.sound(1, SoundKind::Game, {.walls = 0.5f}, all);
        CHECK(frames[0] == 1.0f);
        rack.finish_sounds(all);
        ++blocks;
        CHECK(blocks < 1'000);
    }

    CHECK(blocks > 100);

    // By a mod's hand it runs although it is off, and what is its own is still heard afterwards.
    rack.begin(kBlock);
    fill();
    rack.one(2, 0, 1.0f, all, false);
    CHECK(frames[0] == 0.5f && rack.at(EffectPlace::Sounds));
    rack.begin(kBlock);
    CHECK(rack.at(EffectPlace::Sounds) && !rack.at(EffectPlace::Music));

    // The chat's rack has those that are for it.
    EffectRack chat(kMadeUp, 1, true);

    chat.set_on(0b111);
    chat.begin(kBlock);
    CHECK(chat.at(EffectPlace::Sounds) && !chat.at(EffectPlace::Music));
    CHECK(!chat.at(EffectPlace::World));
}

// ---- Every row ----

// A world with the most of everything, and a sound in it.
constexpr SoundWorld kWorst{.underwater = true, .stun = 1.0f, .closed = 1.0f, .size = 30.0f};
// Such a sound: a blast far away behind a wall.
constexpr SoundSpot kWorstSpot{
    .placed = true, .direction = {150.0f, 0.0f, 5.0f}, .walls = 1.0f, .blast = 2.0f
};

// The whole core with voices that play: `voices` tones of its bank, all of them sent to the reverb as well, and music
// if asked.
struct Scene {
    // The sounds begin at `spot`.
    explicit Scene(int voices, bool reverb = true, const SoundSpot& spot = {})
        : core(std::make_unique<WholeCore>(Filter::Clean)) {
        const std::array<BankSound, 1> sounds{BankSound{.reverb = reverb}};

        const std::uint32_t bank =
            core->registry.add_bank(test::make_playable_bank(test::sounds::make_bank(sounds)));

        core->registry.set_reverb(4, 0x3FFF, 0, 0);

        for (int n = 0; n < voices; ++n) {
            handles.push_back(core->registry.play(
                bank,
                0,
                {.volume = kFullVolume / 12, .pan = kOwnPan, .pitch_mod = -n * 13},
                {.direction = spot.direction, .walls = spot.walls, .blast = spot.blast}
            ));
        }
    }

    // Returns the effects.
    [[nodiscard]] EffectRack& effects() const { return core->mixer.mixer().effects(); }

    // Says that every sound is at `spot`.
    void place(const SoundSpot& spot) const {
        for (const std::uint32_t handle : handles) {
            core->registry.place(
                {.handle = handle,
                 .direction = spot.direction,
                 .walls = spot.walls,
                 .blast = spot.blast}
            );
        }
    }

    // Returns the next `frames` frames of it.
    [[nodiscard]] std::vector<float> mix(std::size_t frames) const {
        const std::size_t from = core->mix.size();

        for (std::size_t done = 0; done < frames; done += kBlock) {
            core->block(kBlock);
        }

        return {core->mix.begin() + static_cast<std::ptrdiff_t>(from), core->mix.end()};
    }

    std::unique_ptr<WholeCore> core;
    std::vector<std::uint32_t> handles;
};

// Returns the root of the mean square of `mix`.
double loudness(std::span<const float> mix) {
    double sum = 0.0;

    for (const float sample : mix) {
        sum += static_cast<double>(sample) * sample;
    }

    return std::sqrt(sum / static_cast<double>(std::max<std::size_t>(mix.size(), 1)));
}

// Checks what every row has to do for row `n`.
void row_keeps_the_rules(std::size_t n) {
    const EffectRow& row = effect_rows()[n];
    const EffectSet bit = EffectSet{1} << n;
    const Scene without(8);
    const Scene with(8);

    // A player finds it by its name, and it says something of itself.
    CHECK(effects_named(names_of(bit)) == bit);
    CHECK(!row.info.label.empty() && !row.info.help.empty());
    // The owner's rule for all of them (the plan, D8).
    CHECK(!row.info.on_in_campaign);

    // On, in a world that gives it nothing to do.
    with.effects().set_on(bit);
    with.place({.placed = true, .direction = {0.0f, 0.0f, 5.0f}});
    without.place({.placed = true, .direction = {0.0f, 0.0f, 5.0f}});
    CHECK(with.mix(kRate / 2) == without.mix(kRate / 2));

    // With all it can have to do.
    const Scene plain(8, false, kWorstSpot);
    const Scene changed(8, false, kWorstSpot);

    changed.effects().set_on(bit);
    changed.effects().set_world(kWorst);
    const std::vector<float> was = plain.mix(kRate);
    const std::vector<float> is = changed.mix(kRate);

    // These two have nothing of what they are for in this scene.
    CHECK((is != was) == (row.info.needs != kNeedsTeam && row.place != EffectPlace::Music));
    CHECK(loudness(is) < loudness(was) * 1.5);

    // Off again: the same as if it had never been, once it is over. Without the game's reverb, which remembers what it
    // was sent for longer than anybody hears it.
    changed.effects().set_on(0);
    (void)changed.mix(kRate * 5);
    (void)plain.mix(kRate * 5);
    CHECK(changed.mix(kRate / 2) == plain.mix(kRate / 2));
}

// Checks that with every effect on, in every layout and through a hold, there are numbers, and none out of reach.
void all_together() {
    for (const Layout layout :
         {Layout::Stereo, Layout::Headphones, Layout::Surround51, Layout::Surround71}) {
        const Scene scene(48, true, kWorstSpot);
        Renderer& renderer = scene.core->mixer;
        std::array<float, kBlock * 2> front{};
        std::array<float, kBlock * kMostChannels> others{};

        const std::span<float> around =
            std::span(others).first(kBlock * (channels_of(layout) - kFrontFeeds));

        scene.effects().set_on((EffectSet{1} << effect_count()) - 1);
        scene.effects().set_world(kWorst);

        for (std::size_t block = 0; block < 480; ++block) {
            const test::RealtimeGuard guard;

            renderer.render(front, block / 60 % 4 == 3, layout, around);

            for (const float sample : front) {
                CHECK(std::isfinite(sample) && std::abs(sample) < 4.0f);
            }

            for (const float sample : around) {
                CHECK(std::isfinite(sample) && std::abs(sample) < 4.0f);
            }
        }
    }
}

// ---- Each by itself ----

// Returns a new effect `row` for one channel.
std::unique_ptr<Effect> make(const EffectRow& row) {
    std::unique_ptr<Effect> effect = row.make();

    effect->prepare({.channels = 1});

    return effect;
}

// Returns `frames` frames of a sine of `hertz`, the same on both sides.
std::vector<float> tone(double hertz, std::size_t frames, double level = 0.2) {
    std::vector<float> samples;

    for (std::size_t n = 0; n < frames; ++n) {
        const auto sample = static_cast<float>(
            level * std::sin(2.0 * std::numbers::pi * hertz * static_cast<double>(n) / kRate)
        );

        samples.insert(samples.end(), 2, sample);
    }

    return samples;
}

// Returns what `effect` makes of `said` at a steady `amount`, once it is there, in dB against what it was.
double change_db(Effect& effect, std::vector<float> said, float amount) {
    const double before = loudness(said);

    effect.start(0);

    for (std::size_t at = 0; at < said.size(); at += kBlock * 2) {
        effect.process(
            {.samples = std::span(said).subspan(at, kBlock * 2), .amount = amount, .speech = {}}
        );
    }

    return 20.0 * std::log10(loudness(std::span(said).last(said.size() / 2)) / before);
}

// Returns row `name` of the table.
const EffectRow& row_named(std::string_view name) {
    const EffectSet set = effects_named(name);

    CHECK(set != 0);

    return effect_rows()[static_cast<std::size_t>(std::countr_zero(set))];
}

// Walls take the highs and leave the lows; a sound that begins behind one is dull from its first frame, one that
// comes out of there is itself again after a tenth of a second.
void occlusion() {
    const EffectRow& row = row_named("occlusion");
    const std::unique_ptr<Effect> effect = make(row);

    CHECK(std::abs(change_db(*effect, tone(100.0, kRate), 1.0f) + 4.0) < 0.5);
    CHECK(change_db(*effect, tone(8'000.0, kRate), 1.0f) < -35.0);
    CHECK(row.amount({.spot = {.walls = 1.0f}, .world = {}}) == 1.0f);
    CHECK(row.amount({.kind = SoundKind::Voice, .spot = {.walls = 1.0f}, .world = {}}) == 0.5f);

    std::vector<float> first = tone(8'000.0, kBlock);

    effect->start(0);
    effect->process({.samples = first, .amount = 1.0f, .speech = {}});
    CHECK(loudness(first) < 0.05);

    // Out from behind it.
    std::vector<float> after = tone(8'000.0, 6'000);

    for (std::size_t at = 0; at < after.size(); at += kBlock * 2) {
        effect->process(
            {.samples = std::span(after).subspan(at, kBlock * 2), .amount = 0.0f, .speech = {}}
        );
    }

    CHECK(loudness(std::span(after).first(1'000)) < 0.03);
    CHECK(std::equal(after.end() - 400, after.end(), tone(8'000.0, 6'000).end() - 400));

    // By the way the game's sounds go: known when it starts.
    const Scene scene(0);
    const std::array<BankSound, 1> sounds{BankSound{}};

    const std::uint32_t bank =
        scene.core->registry.add_bank(test::make_playable_bank(test::sounds::make_bank(sounds)));
    const SoundParams params{.volume = kFullVolume, .pan = kOwnPan};
    const SoundPlace place{.direction = {0.0f, 0.0f, 20.0f}, .walls = 1.0f};

    (void)scene.core->registry.play(bank, 0, params, place);
    const double open = loudness(scene.mix(kRate / 10));

    scene.core->registry.stop_all();
    scene.effects().set_on(effects_named("occlusion"));
    (void)scene.mix(kRate / 10);
    (void)scene.core->registry.play(bank, 0, params, place);
    const double shut = loudness(scene.mix(kRate / 10));

    CHECK(shut < open * 0.8 && shut > open * 0.1);
}

// Over the radio there is the middle of a voice alone, about as loud as it was.
void team_radio() {
    const std::unique_ptr<Effect> effect = make(row_named("team_radio"));

    CHECK(change_db(*effect, tone(100.0, kRate), 1.0f) < -15.0);
    CHECK(change_db(*effect, tone(12'000.0, kRate), 1.0f) < -15.0);
    CHECK(std::abs(change_db(*effect, tone(1'000.0, kRate, 0.1), 1.0f)) < 3.0);
    CHECK(std::abs(change_db(*effect, tone(1'000.0, kRate, 0.6), 1.0f)) < 6.0);

    // In the mix of the voices: far away in the middle, and no quieter than near by.
    const auto spoken = [](const SoundSpot& spot) {
        const auto player = std::make_unique<ChatPlayer>();
        const std::vector<float> said(kChatPart, 0.0f);
        std::vector<float> out(kChatPart * 2);
        std::vector<float> heard;

        player->effects().set_on(effects_named("team_radio"));

        for (std::size_t at = 0; at < 100; ++at) {
            std::vector<float> part;

            for (std::size_t n = 0; n < kChatPart; ++n) {
                part.push_back(
                    static_cast<float>(
                        0.2
                        * std::sin(
                            2.0 * std::numbers::pi * 1'000.0
                            * static_cast<double>(at * kChatPart + n) / kRate
                        )
                    )
                );
            }

            CHECK(player->push(0, {.samples = part, .place = spot, .first = at == 0}));
            std::ranges::fill(out, 0.0f);

            {
                const test::RealtimeGuard guard;

                player->add_to(out, Layout::Stereo, 1.0f);
            }

            heard = out;
        }

        return heard;
    };
    const std::vector<float> near = spoken({.placed = true, .direction = {5.0f, 0.0f, 0.0f}});

    const std::vector<float> far =
        spoken({.placed = true, .direction = {80.0f, 0.0f, 0.0f}, .radio = 1.0f});

    double left = 0.0;
    double right = 0.0;

    for (std::size_t n = 0; n < near.size(); n += 2) {
        left += std::abs(near[n]);
        right += std::abs(near[n + 1]);
    }

    CHECK(right > left * 2.0);

    for (std::size_t n = 0; n < far.size(); n += 2) {
        CHECK(far[n] == far[n + 1]);
    }

    CHECK(loudness(far) >= loudness(near));
}

// A blast far away comes late by its way and soft, one near by at once; and it ends without a click when it is cut.
void distant_echo() {
    const EffectRow& row = row_named("distant_echo");
    const Scene scene(0);
    const std::array<BankSound, 1> sounds{BankSound{}};

    const std::uint32_t bank =
        scene.core->registry.add_bank(test::make_playable_bank(test::sounds::make_bank(sounds)));
    const auto play = [&](float distance, float blast) {
        return scene.core->registry.play(
            bank,
            0,
            {.volume = kFullVolume, .pan = kOwnPan},
            {.direction = {0.0f, 0.0f, distance}, .blast = blast}
        );
    };

    CHECK(row.amount({.spot = {.direction = {100.0f, 0.0f, 0.0f}}, .world = {}}) == 0.0f);
    CHECK(
        row.amount({.spot = {.direction = {20.0f, 0.0f, 0.0f}, .blast = 1.0f}, .world = {}}) == 0.0f
    );
    CHECK(
        row.amount({.spot = {.direction = {500.0f, 0.0f, 0.0f}, .blast = 1.0f}, .world = {}})
        == 1.0f
    );

    scene.effects().set_on(effects_named("distant_echo"));

    // A fifth of a second away.
    const std::uint32_t handle = play(68.6f, 1.0f);
    std::vector<float> mix = scene.mix(kRate);

    const auto first =
        std::ranges::find_if(mix, [](float sample) { return std::abs(sample) > 1e-3f; });
    const auto late = static_cast<std::size_t>(first - mix.begin()) / 2;

    CHECK(late > kRate / 5 - 100 && late < kRate / 5 + 400);
    scene.core->registry.stop(handle);
    mix = scene.mix(kRate);

    double steepest = 0.0;

    for (std::size_t n = 2; n < mix.size(); ++n) {
        steepest = std::max(steepest, std::abs(static_cast<double>(mix[n]) - mix[n - 2]));
    }

    const double soft = loudness(std::span(mix).first(kRate / 2));

    CHECK(steepest < 0.1);
    CHECK(loudness(std::span(mix).last(2'000)) == 0.0);

    // Near by, and any other sound.
    (void)play(20.0f, 1.0f);
    CHECK(loudness(scene.mix(kRate / 10)) > soft);
    scene.core->registry.stop_all();
    (void)scene.mix(kRate);
    (void)play(68.6f, 0.0f);
    CHECK(loudness(scene.mix(kRate / 10)) > soft);
}

// How long a click rings by the room around, in seconds until it is 40 dB down; 0 for not at all.
double rings(float closed, float size) {
    const std::unique_ptr<Effect> effect = make(row_named("room"));
    std::vector<float> block(kBlock * 2);
    double most = 0.0;
    double last = 0.0;

    for (std::size_t at = 0; at < kRate * 4; at += kBlock) {
        effect->set({.closed = closed, .size = size});
        std::ranges::fill(block, 0.0f);

        // Once the room has come.
        if (at == kRate) {
            block[0] = block[1] = 0.8f;
        }

        const std::vector<float> before = block;

        effect->process({.samples = block, .amount = 1.0f, .speech = {}});
        CHECK(block == before);
        std::ranges::fill(block, 0.0f);
        effect->finish(block);

        const double now = loudness(block);

        most = std::max(most, now);
        last = now > most / 100.0 ? static_cast<double>(at) / kRate - 1.0 : last;
    }

    CHECK(most > 0.0 || effect->resting());

    return most > 0.0 ? last : 0.0;
}

// A bunker, a cave and open land differ.
void room() {
    const double open = rings(0.0f, 0.0f);
    const double bunker = rings(1.0f, 5.0f);
    const double cave = rings(1.0f, 30.0f);

    std::printf("a bunker rings for %.2f s, a cave for %.2f s\n", bunker, cave);
    CHECK(open == 0.0 && bunker > 0.1 && cave > bunker * 1.5);
}

// Under water the game is dull, its reverb with it, and the port's menu is not.
void underwater() {
    CHECK(change_db(*make(row_named("underwater")), tone(8'000.0, kRate), 1.0f) < -35.0);
    CHECK(change_db(*make(row_named("underwater")), tone(100.0, kRate), 1.0f) > -1.0);

    const Scene scene(4);
    const Sample menu(test::sounds::sine(6'000.0, kRate, kRate, 0.5), 1, 0);

    scene.effects().set_on(effects_named("underwater"));
    scene.effects().set_world({.underwater = true});
    (void)scene.mix(kRate / 2);
    const double dull = test::sounds::find_tone(scene.mix(kRate / 10), 6'000.0).level;

    CHECK(scene.core->mixer.board().play(PortUser::Menu, menu, {}));
    (void)scene.mix(kBlock * 4);
    CHECK(dull < 0.01);
    CHECK(test::sounds::find_tone(scene.mix(kRate / 10), 6'000.0).level > 0.45);
}

// The music goes down by 8 dB under speech, stays there between two words, and comes back.
void ducking() {
    const std::unique_ptr<Effect> effect = make(row_named("ducking"));
    const std::vector<float> speech(kBlock * 2, 0.1f);
    std::vector<float> music(kBlock * 2);
    float down = 1.0f;

    const auto run = [&](std::size_t frames, bool said) {
        for (std::size_t at = 0; at < frames; at += kBlock) {
            std::ranges::fill(music, 0.5f * down);
            effect->process(
                {.samples = music,
                 .amount = 1.0f,
                 .speech = said ? std::span<const float>(speech) : std::span<const float>(),
                 .down = {down, down}}
            );
        }

        return music.back();
    };

    CHECK(run(kRate, false) == 0.5f);
    CHECK(std::abs(run(6'000, true) - 0.2f) < 1e-3f);
    CHECK(std::abs(run(20'000, false) - 0.2f) < 1e-3f);
    CHECK(run(60'000, false) == 0.5f);

    // The console's library has it down already: further than this one would, or not as far.
    down = 0.16f;
    CHECK(run(6'000, true) == 0.5f * down);
    down = 0.6f;
    CHECK(std::abs(run(6'000, true) - 0.2f) < 1e-3f);
}

// A blast near by dulls everything, less and less.
void stun() {
    const EffectRow& row = row_named("stun");

    CHECK(change_db(*make(row), tone(8'000.0, kRate), 1.0f) < -40.0);
    CHECK(change_db(*make(row), tone(8'000.0, kRate), 0.3f) > -5.0);
    CHECK(row.amount({.spot = {}, .world = {.stun = 0.4f}}) == 0.4f);
}

// ---- What they cost ----

// Prints what row `n` costs with 48 voices, or all of them for the number past the last, in percent of a core, and
// returns it: the difference of two medians of nine runs of ten seconds, taken in turn.
double cost(std::size_t n, std::size_t seconds) {
    const bool all = n == effect_count();
    const EffectSet set = all ? (EffectSet{1} << effect_count()) - 1 : EffectSet{1} << n;
    const Scene without(48, true, kWorstSpot);
    const Scene with(48, true, kWorstSpot);
    std::array<std::vector<double>, 2> times;
    std::vector<float> out(kBlock * 2);
    const AudioFloatMode mode;

    with.effects().set_on(set);
    with.effects().set_world(kWorst);

    for (const Scene* scene : {&without, &with}) {
        (void)scene->mix(kRate);
    }

    for (int run = 0; run < 9; ++run) {
        for (std::size_t which = 0; which < 2; ++which) {
            Renderer& renderer = (which == 0 ? without : with).core->mixer;
            const auto start = std::chrono::steady_clock::now();

            for (std::size_t done = 0; done < seconds * kRate; done += kBlock) {
                renderer.render(out);
            }

            const std::chrono::duration<double> taken = std::chrono::steady_clock::now() - start;

            times[which].push_back(taken.count() / static_cast<double>(seconds) * 100.0);
        }
    }

    for (std::vector<double>& runs : times) {
        std::ranges::sort(runs);
    }

    const double share = times[1][4] - times[0][4];
    const std::string name = all ? "all together" : std::string(effect_info(n).name);

    std::printf("%-14s %6.3f %% of a core\n", name.c_str(), share);

    return share;
}

}  // namespace

int main(int argc, char** argv) {
    rack();
    CHECK(effects_named("no_such_effect") == 0 && names_of(0).empty());

    for (std::size_t n = 0; n < effect_count(); ++n) {
        row_keeps_the_rules(n);
    }

    all_together();
    occlusion();
    team_radio();
    distant_echo();
    room();
    underwater();
    ducking();
    stun();

    // Only when asked: another program's work would fail it.
    if (argc > 1 && std::string_view(argv[1]) == "time") {
        double sum = 0.0;

        for (std::size_t n = 0; n <= effect_count(); ++n) {
            sum = cost(n, 10);
        }

        // The plan's budget for all of them.
        CHECK(sum <= 3.0);
    }

    std::puts("the effects: ok");

    return 0;
}
