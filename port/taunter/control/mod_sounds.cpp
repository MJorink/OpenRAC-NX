// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mods' calls (mod_sounds.h).

#include "taunter/control/mod_sounds.h"

#include <algorithm>
#include <optional>
#include <utility>

namespace openrac::taunter {

int EngineModSounds::add(std::span<const std::int16_t> samples, int channels, std::uint32_t rate) {
    // Another thread's.
    if (!m_calls.on_game_thread()) {
        return -1;
    }

    m_sounds.push_back(
        {.once = std::make_unique<Sample>(samples, channels),
         .looped = nullptr,
         .speed = static_cast<float>(rate) / 48'000.0f}
    );

    return static_cast<int>(m_sounds.size() - 1);
}

EngineModSounds::Voice* EngineModSounds::find(std::uint32_t handle) {
    std::erase_if(m_voices, [this](const Voice& voice) {
        return voice.waits == nullptr && !m_board.playing(voice.sound);
    });
    const auto found = std::ranges::find(m_voices, handle, &Voice::handle);

    return found != m_voices.end() ? &*found : nullptr;
}

const Sample* EngineModSounds::wanted(int sound, bool loop) {
    // Another thread's, or none there is.
    if (!m_calls.on_game_thread() || sound < 0
        || static_cast<std::size_t>(sound) >= m_sounds.size()) {
        return nullptr;
    }

    (void)find(0);

    // As many as they may have.
    if (m_voices.size() >= kModVoices) {
        return nullptr;
    }

    Loaded& loaded = m_sounds[static_cast<std::size_t>(sound)];

    // Its end is made to go on at its beginning.
    if (loop && loaded.looped == nullptr) {
        const Sample& once = *loaded.once;

        loaded.looped = std::make_unique<Sample>(
            std::span(once.data(), once.size() * static_cast<std::size_t>(once.channels())),
            once.channels(),
            std::size_t{0}
        );
    }

    return loop ? loaded.looped.get() : loaded.once.get();
}

std::uint32_t EngineModSounds::keep(
    const PortSound& sound, const Sample* waits, float own_speed, const PortAsk& ask
) {
    const std::uint32_t handle = m_next++;

    // 0 is no voice.
    if (m_next == 0) {
        m_next = 1;
    }

    m_voices.push_back(
        {.handle = handle, .sound = sound, .waits = waits, .own_speed = own_speed, .ask = ask}
    );

    return handle;
}

std::uint32_t EngineModSounds::play(int sound, float volume, float pitch, bool loop) {
    const Sample* const sample = wanted(sound, loop);

    if (sample == nullptr) {
        return 0;
    }

    const float own_speed = m_sounds[static_cast<std::size_t>(sound)].speed;
    const PortAsk ask{.speed = own_speed * pitch, .volume = volume};
    const std::optional<PortSound> placed = m_board.play(PortUser::Mods, *sample, ask);

    // Only while no mixer runs and very many were stopped.
    return placed ? keep(*placed, nullptr, own_speed, ask) : 0;
}

std::uint32_t EngineModSounds::play_at(
    int sound, const SoundParts& parts, const SoundSpot& spot, float gain
) {
    const Sample* const sample = wanted(sound, parts.loop);

    if (sample == nullptr) {
        return 0;
    }

    const float own_speed = m_sounds[static_cast<std::size_t>(sound)].speed;

    return keep(
        {},
        sample,
        own_speed,
        {.speed = own_speed * parts.pitch,
         .volume = parts.volume,
         .placed = spot.placed,
         .direction = spot.direction,
         .reach = gain}
    );
}

void EngineModSounds::ticked() {
    for (Voice& voice : m_voices) {
        if (voice.waits != nullptr) {
            // Without a place on the board it is over at once, as in play().
            voice.sound =
                m_board.play(PortUser::Mods, *voice.waits, voice.ask).value_or(PortSound{});
            voice.waits = nullptr;
        }
    }
}

EffectSet EngineModSounds::effects() const {
    EffectSet set = 0;

    for (const Voice& voice : m_voices) {
        set |= voice.ask.effect >= 0 ? EffectSet{1} << voice.ask.effect : 0;
    }

    return set;
}

void EngineModSounds::tell(const Voice& voice) {
    if (voice.waits == nullptr) {
        m_board.set(voice.sound, voice.ask);
    }
}

bool EngineModSounds::place(std::uint32_t voice, const SoundSpot& spot, float gain) {
    Voice* const found = m_calls.on_game_thread() ? find(voice) : nullptr;

    // It is over.
    if (found == nullptr) {
        return false;
    }

    found->ask.placed = spot.placed;
    found->ask.direction = spot.direction;
    found->ask.reach = gain;
    tell(*found);

    return true;
}

bool EngineModSounds::set_effect(std::uint32_t voice, int effect, float amount) {
    Voice* const found = m_calls.on_game_thread() ? find(voice) : nullptr;

    if (found == nullptr) {
        return false;
    }

    // None: the one it has goes on with nothing of it.
    if (effect == 0) {
        found->ask.amount = 0.0f;
        tell(*found);

        return true;
    }

    for (std::size_t n = 0; n < effect_count(); ++n) {
        if (effect_info(n).mod_number == effect) {
            m_rack.make(EffectSet{1} << n);
            found->ask.effect = static_cast<int>(n);
            found->ask.amount = amount;
            tell(*found);

            return true;
        }
    }

    return false;
}

bool EngineModSounds::set(std::uint32_t voice, float volume, float pitch) {
    // Another thread's.
    if (!m_calls.on_game_thread()) {
        return false;
    }

    Voice* const found = find(voice);

    // It is over; or that was all that is asked.
    if (found == nullptr || volume < 0.0f) {
        return found != nullptr;
    }

    found->ask.speed = found->own_speed * pitch;
    found->ask.volume = volume;
    tell(*found);

    return true;
}

void EngineModSounds::stop(std::uint32_t voice) {
    // Another thread's.
    if (!m_calls.on_game_thread()) {
        return;
    }

    // For the mod it is over now.
    if (const Voice* const found = find(voice)) {
        // One that waits is not on the board yet.
        if (found->waits == nullptr) {
            m_board.stop(found->sound);
        }

        std::erase_if(m_voices, [voice](const Voice& v) { return v.handle == voice; });
    }
}

}  // namespace openrac::taunter
