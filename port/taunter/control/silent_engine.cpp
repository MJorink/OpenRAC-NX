// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The answers silent_engine.h promises.

#include "taunter/control/silent_engine.h"

#include <algorithm>

#include "taunter/control/bank_loader.h"
#include "taunter/control/snapshot.h"

namespace openrac::taunter {
namespace {

// The bank sounds: their banks alone.
class SilentSounds final : public Sounds {
public:
    explicit SilentSounds(const Host& host) : m_loader(host) {}

    std::uint32_t load_bank(std::span<const std::uint8_t> bytes) override {
        return BankLoader::has_bank(bytes) ? next_bank++ : 0;
    }

    std::uint32_t load_bank_from_disc(std::uint32_t sector, std::uint32_t offset) override {
        return m_loader.has_bank_on_disc(sector, offset) ? next_bank++ : 0;
    }

    void unload_bank(std::uint32_t /*bank*/) override {}

    std::uint32_t play(
        std::uint32_t /*bank*/, std::int32_t /*sound*/, const SoundParams& /*params*/
    ) override {
        return 0;
    }

    std::uint32_t set_params(
        std::uint32_t /*sound*/, std::int32_t /*mask*/, const SoundParams& /*params*/
    ) override {
        return 0;
    }

    bool playing(std::uint32_t /*sound*/) override { return false; }

    void stop(std::uint32_t /*sound*/) override {}

    void stop_all() override {}

    void stop_groups(std::uint32_t /*mask*/) override {}

    void set_heard(std::uint32_t /*sound*/, std::int32_t /*volume*/) override {}

    void set_group_volume(std::int32_t group, std::int32_t volume) override {
        volumes[static_cast<std::size_t>(group)] = volume;
    }

    void pause_groups(std::uint32_t /*mask*/) override {}

    void continue_groups(std::uint32_t /*mask*/) override {}

    void pause(std::uint32_t /*sound*/, bool /*paused*/) override {}

    void set_register(std::int32_t /*number*/, std::int8_t /*value*/) override {}

    void set_mono(bool /*mono*/) override {}

    void set_reverb(
        std::int32_t /*type*/,
        std::int32_t /*depth*/,
        std::int32_t /*delay*/,
        std::int32_t /*feedback*/
    ) override {}

    void glide_reverb(std::int32_t /*depth*/, std::int32_t /*delta*/) override {}

    void set_ducker(std::size_t /*index*/, const DuckerSetting& /*setting*/) override {}

    std::uint32_t next_bank = 1;                        // The handle the next bank gets.
    std::array<std::int32_t, kVolumeGroups> volumes{};  // By group, for a save state.

private:
    BankLoader m_loader;  // Finds a bank on the disc.
};

// The recordings: none.
class SilentStreams final : public Streams {
public:
    std::uint32_t play(const StreamRequest& /*request*/) override { return 0; }

    bool live(std::uint32_t /*stream*/) override { return false; }

    bool buffered(std::uint32_t /*stream*/) override { return false; }

    std::int32_t remaining_ms(std::uint32_t /*stream*/) override { return 0; }

    std::int32_t track_count(std::uint32_t /*stream*/) override { return 0; }

    void stop(std::uint32_t /*stream*/) override {}

    void pause(std::uint32_t /*stream*/, bool /*paused*/) override {}

    void set_volume(std::uint32_t /*stream*/, std::int32_t /*volume*/) override {}

    void hold_music(bool /*held*/) override {}

    void set_group_gain(std::int32_t /*group*/, float /*gain*/) override {}

    std::size_t states(std::span<StreamState> /*states*/) override { return 0; }

    void read_at_once(bool /*at_once*/) override {}

    [[nodiscard]] bool reads_at_once() const override { return false; }

    void stop_readers() override {}
};

// The mods' sounds: a copy has no mods.
class SilentMods final : public ModSounds {
public:
    int add(
        std::span<const std::int16_t> /*samples*/, int /*channels*/, std::uint32_t /*rate*/
    ) override {
        return m_next++;
    }

    std::uint32_t play(int /*sound*/, float /*volume*/, float /*pitch*/, bool /*loop*/) override {
        return 0;
    }

    std::uint32_t play_at(
        int /*sound*/, const SoundParts& /*parts*/, const SoundSpot& /*spot*/, float /*gain*/
    ) override {
        return 0;
    }

    bool place(std::uint32_t /*voice*/, const SoundSpot& /*spot*/, float /*gain*/) override {
        return false;
    }

    bool set_effect(std::uint32_t /*voice*/, int /*effect*/, float /*amount*/) override {
        return false;
    }

    bool set(std::uint32_t /*voice*/, float /*volume*/, float /*pitch*/) override { return false; }

    void stop(std::uint32_t /*voice*/) override {}

private:
    int m_next = 0;  // The next sound's number.
};

}  // namespace

struct SilentEngine::Answers {
    explicit Answers(const Host& host) : sounds(host) { sounds.volumes.fill(0x400); }

    SilentSounds sounds;
    SilentStreams streams;
    SilentMods mods;
};

SilentEngine::SilentEngine(const Host& host) : m_answers(std::make_unique<Answers>(host)) {}

SilentEngine::~SilentEngine() = default;

Sounds& SilentEngine::sounds() {
    return m_answers->sounds;
}

Streams& SilentEngine::streams() {
    return m_answers->streams;
}

ModSounds& SilentEngine::mods() {
    return m_answers->mods;
}

void SilentEngine::render(std::span<float> out) {
    std::ranges::fill(out, 0.0f);
}

void SilentEngine::render(std::span<float> out, Layout /*layout*/) {
    render(out);
}

void SilentEngine::render_limited(std::span<std::int16_t> out) {
    std::ranges::fill(out, std::int16_t{0});
}

bool SilentEngine::save_snapshot(std::span<std::uint8_t> output) {
    return write_snapshot(
        {.next_bank = m_answers->sounds.next_bank,
         .next_sound = 1,
         .group_volumes = m_answers->sounds.volumes,
         .banks = {}},
        output
    );
}

bool SilentEngine::load_snapshot(std::span<const std::uint8_t> input) {
    const auto snapshot = read_snapshot(input);

    // A damaged one changes nothing.
    if (!snapshot) {
        return false;
    }

    m_answers->sounds.next_bank = snapshot->next_bank;
    m_answers->sounds.volumes = snapshot->group_volumes;

    return true;
}

}  // namespace openrac::taunter
