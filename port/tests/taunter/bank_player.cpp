// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The game bank_player.h promises.

#include "tests/taunter/bank_player.h"

#include <algorithm>
#include <array>

#include "tests/taunter/realtime_guard.h"

namespace openrac::test {

using taunter::SoundParams;

namespace {

// The output's rate in frames a second.
constexpr int kRate = 48'000;

}  // namespace

void Tally::add(const Tally& other) {
    sounds += other.sounds;
    played += other.played;
    blocks += other.blocks;
    silent += other.silent;
    most_voices = std::max(most_voices, other.most_voices);
    groups.insert(other.groups.begin(), other.groups.end());

    // The counts by kind.
    for (const auto& [kind, count] : other.left_out) {
        left_out[kind] += count;
    }

    // And by type.
    for (const auto& [type, count] : other.grains) {
        grains[type] += count;
    }
}

BankPlayer::BankPlayer(std::span<const std::uint8_t> file, Record& record) : m_record(record) {
    const assets::SoundBank bank = assets::parse_sound_bank(file);

    m_bank = m_registry.add_bank(make_playable_bank(file));
    m_sounds = bank.sounds;
    m_tally.sounds = m_sounds.size();

    // What the bank is made of.
    for (const assets::Grain& grain : bank.grains) {
        ++m_tally.grains[static_cast<int>(grain.type)];
    }

    // The groups.
    for (const assets::SfxSound& sound : m_sounds) {
        m_tally.groups.insert(sound.volume_group);
    }
}

SoundParams BankPlayer::some_params() {
    const std::array<std::int32_t, 6> volumes{0x7FFF'FFFF, -90, 200, 512, 0x400, 0x400};
    const std::array<std::int32_t, 6> pans{-1, -1, -2, 45, 180, 300};

    return {
        volumes[static_cast<std::size_t>(below(6))],
        pans[static_cast<std::size_t>(below(6))],
        below(3) == 0 ? below(3000) - 1500 : 0,
        below(3) == 0 ? below(0x10000) - 0x8000 : 0,
    };
}

std::uint32_t BankPlayer::play(std::int32_t sound, const SoundParams& params) {
    const std::uint32_t handle = m_registry.play(m_bank, sound, params);

    m_record.said(handle);
    m_tally.played += handle != 0 ? 1 : 0;

    return handle;
}

void BankPlayer::change(std::uint32_t handle) {
    const SoundParams params = some_params();
    const auto mask = static_cast<std::uint32_t>(below(16));

    // One of the things a game does to a sound.
    switch (below(6)) {
        case 0:
            m_registry.set_params(handle, 3, params);
            break;
        case 1:
            m_registry.set_params(handle, 8, params);
            break;
        case 2:
            m_registry.set_params(handle, 0x10, params);
            break;
        case 3:
            m_registry.pause_groups(mask);
            break;
        case 4:
            m_registry.set_group_volume(mask, 0x300);
            break;
        default:
            m_registry.continue_groups(0xFFFF);
            break;
    }
}

void BankPlayer::stop(std::uint32_t handle) {
    m_registry.stop(handle);
}

std::size_t BankPlayer::active_voices() {
    std::size_t active = 0;

    for (std::size_t voice = 0; voice < taunter::kGameVoices; ++voice) {
        active += m_mixer.mixer().active(voice) ? 1 : 0;
    }

    return active;
}

bool BankPlayer::mix(int frames) {
    bool heard = false;

    // Ends early when nothing plays any more, which the mixer knows after a block; the reverb is off.
    do {
        const auto block = static_cast<std::size_t>(std::min(frames, below(1200) + 1));
        std::vector<float> mixed(block * 2);

        {
            // The mixer's thread may not use the heap, whatever the scripts do.
            const RealtimeGuard guard;

            m_mixer.render(mixed);
        }

        m_registry.tick();
        ++m_tally.blocks;
        m_record.heard(mixed);
        m_record.said(static_cast<std::int64_t>(m_mixer.sequencer().sounds()));
        m_tally.most_voices = std::max(m_tally.most_voices, active_voices());
        heard = heard || std::ranges::any_of(mixed, [](float sample) { return sample != 0.0f; });
        frames -= static_cast<int>(block);
    } while (frames > 0 && m_mixer.sequencer().sounds() > 0);

    return heard;
}

void BankPlayer::play_each_alone() {
    // Each sound of the bank.
    for (std::int32_t sound = 0; sound < std::ssize(m_sounds); ++sound) {
        // As it is, for three seconds or to its end.
        std::uint32_t handle = play(sound, {0x400, -1, 0, 0});
        const bool heard = mix(3 * kRate);

        m_tally.silent += handle != 0 && !heard ? 1 : 0;
        stop(handle);
        mix(kRate);

        // Again, changed in every way while it plays, and released.
        handle = play(sound, some_params());

        // Ten changes, a tenth of a second each.
        for (int i = 0; i < 10; ++i) {
            mix(kRate / 10);
            change(handle);
        }

        m_registry.continue_groups(0xFFFF);
        stop(handle);
        mix(kRate);
        // Whatever still plays then is cut.
        m_registry.stop_all();
        mix(1);
    }
}

void BankPlayer::play_crowds() {
    std::vector<std::uint32_t> handles;

    // A second for each eight sounds, a few new ones every hundredth: far more than there are voices.
    for (std::size_t i = 0; i < 100 + m_sounds.size() * 12; ++i) {
        // A new one, or two.
        for (int n = below(3); n > 0; --n) {
            // One draw after the other: compilers work out the arguments of a call in orders of their own.
            const SoundParams params = some_params();

            handles.push_back(play(below(static_cast<std::uint32_t>(m_sounds.size())), params));
        }

        // The game changes some and stops some.
        if (!handles.empty()) {
            const auto which =
                static_cast<std::size_t>(below(static_cast<std::uint32_t>(handles.size())));

            change(handles[which]);

            // The older they are, the likelier they are over anyway.
            if (handles.size() > 60) {
                stop(handles.front());
                handles.erase(handles.begin());
            }
        }

        mix(kRate / 100);
    }

    m_registry.stop_all();
    mix(1);
}

Tally BankPlayer::tally() {
    // The sequencer's own count of what it left out.
    constexpr std::array<const char*, taunter::kUnsupportedKinds> kNames{
        "tone dropped: no voice",
        "cross-bank reference grain",
        "child sound or branch grain",
        "plugin message grain",
        "endless grains",
    };

    for (std::size_t kind = 0; kind < kNames.size(); ++kind) {
        const std::size_t count = m_mixer.sequencer().library().unsupported_counts()[kind];

        m_tally.left_out[kNames[kind]] += count;
        m_record.said(static_cast<std::int64_t>(count));
    }

    return m_tally;
}

}  // namespace openrac::test
