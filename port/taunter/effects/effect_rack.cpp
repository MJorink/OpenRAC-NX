// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The rack (effect_rack.h).

#include "taunter/effects/effect_rack.h"

#include <algorithm>

namespace openrac::taunter {
namespace {

// How long an effect that was turned off is still run, so that it fades: longer than any of them takes to ease its
// amount.
constexpr std::int32_t kLeave = 24'000;

// Returns the spot of what has none.
const SoundSpot& nowhere() noexcept {
    static constexpr SoundSpot kNowhere{};

    return kNowhere;
}

}  // namespace

EffectRack::EffectRack(std::span<const EffectRow> rows, std::size_t sounds, bool chat)
    : m_count(rows.size()),
      m_chat(chat),
      m_sounds(sounds),
      m_wanted(0) {
    for (std::size_t n = 0; n < rows.size(); ++n) {
        m_slots[n].row = &rows[n];
    }
}

void EffectRack::make(EffectSet effects) {
    for (std::size_t n = 0; n < m_count; ++n) {
        Slot& slot = m_slots[n];

        // Not wanted, there, or not for this rack.
        if ((effects >> n & 1) == 0 || slot.owned != nullptr
            || (m_chat && !slot.row->info.on_chat)) {
            continue;
        }

        // It has room for every channel, whichever it uses.
        slot.owned = slot.row->make();
        slot.owned->prepare({.channels = m_sounds + kSharedChannels});
        slot.made.store(slot.owned.get(), std::memory_order_release);
    }
}

void EffectRack::set_on(EffectSet effects) {
    make(effects);
    // The mixer sees them made before it sees them on.
    m_wanted.store(effects, std::memory_order_release);
}

void EffectRack::set_world(const SoundWorld& world) noexcept {
    // Numbers by themselves: each is eased, so that it does not matter which comes first.
    m_underwater.store(world.underwater, std::memory_order_relaxed);
    m_stun.store(world.stun, std::memory_order_relaxed);
    m_closed.store(world.closed, std::memory_order_relaxed);
    m_size.store(world.size, std::memory_order_relaxed);
}

void EffectRack::begin(std::size_t frames) noexcept {
    const EffectSet wanted = m_wanted.load(std::memory_order_acquire);

    m_places = {};
    m_world = {
        .underwater = m_underwater.load(std::memory_order_relaxed),
        .stun = m_stun.load(std::memory_order_relaxed),
        .closed = m_closed.load(std::memory_order_relaxed),
        .size = m_size.load(std::memory_order_relaxed),
    };

    for (std::size_t n = 0; n < m_count; ++n) {
        Slot& slot = m_slots[n];

        slot.effect = slot.made.load(std::memory_order_acquire);

        if (slot.effect == nullptr) {
            continue;
        }

        slot.on = (wanted >> n & 1) != 0;

        // One that is off runs until it has faded, and nothing of it is to come.
        if (slot.on) {
            slot.left = kLeave;
        } else if (slot.left == 0) {
            continue;
        } else if (slot.effect->resting()) {
            slot.left = std::max(slot.left - static_cast<std::int32_t>(frames), 0);
        }

        // Over: it begins anew the next time.
        if (slot.left == 0) {
            for (std::size_t channel = 0; channel < m_sounds + kSharedChannels; ++channel) {
                slot.effect->start(channel);
            }

            continue;
        }

        slot.effect->set(m_world);
        m_places[static_cast<std::size_t>(slot.row->place)] |= EffectSet{1} << n;
    }
}

void EffectRack::start(std::size_t sound) noexcept {
    for (Slot& slot : slots()) {
        if (slot.effect != nullptr && slot.row->place == EffectPlace::Sounds) {
            slot.effect->start(sound);
        }
    }
}

void EffectRack::sound(
    std::size_t sound, SoundKind kind, const SoundSpot& spot, std::span<float> frames, bool last
) noexcept {
    // One after the other.
    for (Slot& slot : slots()) {
        if (slot.left > 0 && slot.row->place == EffectPlace::Sounds) {
            const float amount =
                slot.on ? slot.row->amount({.kind = kind, .spot = spot, .world = m_world}) : 0.0f;

            slot.effect->process(
                {.samples = frames, .channel = sound, .amount = amount, .speech = {}, .last = last}
            );
        }
    }
}

void EffectRack::one(
    std::size_t sound, std::size_t effect, float amount, std::span<float> frames, bool last
) noexcept {
    Slot& slot = m_slots[effect];

    slot.effect = slot.made.load(std::memory_order_acquire);

    // Nobody made it: the sound stays as it is.
    if (slot.effect == nullptr) {
        return;
    }

    // What it has of its own is heard as long as there is any, from this block on.
    slot.left = std::max(slot.left, kLeave);

    if (slot.row->place == EffectPlace::Sounds) {
        m_places[static_cast<std::size_t>(EffectPlace::Sounds)] |= EffectSet{1} << effect;
    }

    slot.effect->process(
        {.samples = frames, .channel = sound, .amount = amount, .speech = {}, .last = last}
    );
}

void EffectRack::finish_sounds(std::span<float> out) noexcept {
    std::array<float, kMostEffectFrames * 2> samples{};
    const std::span<float> own = std::span(samples).first(out.size());

    for (Slot& slot : slots()) {
        if (slot.left > 0 && slot.row->place == EffectPlace::Sounds) {
            slot.effect->finish(own);
        }
    }

    for (std::size_t n = 0; n < out.size(); n += 2) {
        const float level = m_level.next();

        out[n] += own[n] * level;
        out[n + 1] += own[n + 1] * level;
    }
}

void EffectRack::shared(EffectPlace place, EffectBlock block) noexcept {
    block.channel += m_sounds;

    for (Slot& slot : slots()) {
        if (slot.left > 0 && slot.row->place == place) {
            block.amount = slot.on ? slot.row->amount({.spot = nowhere(), .world = m_world}) : 0.0f;
            slot.effect->process(block);
        }
    }
}

void EffectRack::music(
    std::span<float> frames, std::span<const float> speech, const std::array<float, 2>& down
) noexcept {
    shared(
        EffectPlace::Music,
        {.samples = frames, .channel = kMusicChannel, .speech = speech, .down = down}
    );
}

void EffectRack::world(std::span<float> front, std::span<float> around) noexcept {
    const std::size_t frames = front.size() / 2;
    const std::size_t others = around.size() / frames;
    std::array<float, kMostEffectFrames * 2> samples{};
    const std::span<float> pair = std::span(samples).first(front.size());

    shared(EffectPlace::World, {.samples = front, .channel = kWorldChannel});

    // The others in pairs, as an effect has them.
    for (std::size_t first = 0; first < others; first += 2) {
        for (std::size_t n = 0; n < frames; ++n) {
            pair[n * 2] = around[n * others + first];
            pair[n * 2 + 1] = around[n * others + first + 1];
        }

        shared(EffectPlace::World, {.samples = pair, .channel = kWorldChannel + 1 + first / 2});

        for (std::size_t n = 0; n < frames; ++n) {
            around[n * others + first] = pair[n * 2];
            around[n * others + first + 1] = pair[n * 2 + 1];
        }
    }
}

void EffectRack::go_on() noexcept {
    m_level = Ramp(0.0f);
    m_level.go_to(1.0f, kPauseFade);
}

}  // namespace openrac::taunter
