// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The board's two sides (port_board.h).

#include "taunter/mix/port_board.h"

#include <span>

namespace openrac::taunter {
namespace {

// Returns the first place of `user`.
constexpr std::size_t first_of(PortUser user) noexcept {
    return static_cast<std::size_t>(user) * PortBoard::kPlacesEach;
}

// Returns the bus of `user`.
constexpr Bus bus_of(PortUser user) noexcept {
    return user == PortUser::Mods ? Bus::Mods : Bus::Menu;
}

}  // namespace

void PortBoard::write(Place& place, const PortAsk& ask) noexcept {
    place.speed.store(ask.speed, std::memory_order_relaxed);
    place.volume.store(ask.volume, std::memory_order_relaxed);
    place.placed.store(ask.placed, std::memory_order_relaxed);

    for (std::size_t n = 0; n < place.direction.size(); ++n) {
        place.direction[n].store(ask.direction[n], std::memory_order_relaxed);
    }

    place.reach.store(ask.reach, std::memory_order_relaxed);
    place.effect.store(ask.effect, std::memory_order_relaxed);
    place.amount.store(ask.amount, std::memory_order_relaxed);
}

PortSettings PortBoard::read(const Place& place, float gain) noexcept {
    const float level = place.volume.load(std::memory_order_relaxed) * gain;
    PortSettings settings{
        .speed = place.speed.load(std::memory_order_relaxed),
        .gain = {level, level},
        .placed = place.placed.load(std::memory_order_relaxed),
        .reach = place.reach.load(std::memory_order_relaxed),
        .effect = place.effect.load(std::memory_order_relaxed),
        .amount = place.amount.load(std::memory_order_relaxed),
    };

    for (std::size_t n = 0; n < place.direction.size(); ++n) {
        settings.direction[n] = place.direction[n].load(std::memory_order_relaxed);
    }

    return settings;
}

std::optional<PortSound> PortBoard::play(
    PortUser user, const Sample& sample, const PortAsk& ask
) noexcept {
    const std::size_t first = first_of(user);

    // The first place whose last sound is over.
    for (std::size_t n = first; n < first + kPlacesEach; ++n) {
        Place& place = m_places[n];
        const std::uint32_t asked = place.asked.load(std::memory_order_relaxed);

        // Its sound plays, or is to.
        if (place.over.load(std::memory_order_acquire) != asked) {
            continue;
        }

        place.sample.store(&sample, std::memory_order_relaxed);
        write(place, ask);
        place.asked.store(asked + 1, std::memory_order_release);

        return PortSound{static_cast<std::uint32_t>(n), asked + 1};
    }

    return std::nullopt;
}

void PortBoard::set(const PortSound& sound, const PortAsk& ask) noexcept {
    // Another's place by now, or nobody's.
    if (!playing(sound)) {
        return;
    }

    write(m_places[sound.place], ask);
}

void PortBoard::stop(const PortSound& sound) noexcept {
    // The same.
    if (playing(sound)) {
        m_places[sound.place].stopped.store(sound.use, std::memory_order_release);
    }
}

bool PortBoard::playing(const PortSound& sound) const noexcept {
    const Place& place = m_places[sound.place];

    return sound.use != 0 && place.asked.load(std::memory_order_relaxed) == sound.use
           && place.over.load(std::memory_order_acquire) != sound.use;
}

void PortBoard::act(Mixer& mixer, float effects, bool held) noexcept {
    // The game's stand still with it.
    if (!held) {
        act_for(PortUser::Mods, mixer, effects);
    }

    act_for(PortUser::Menu, mixer, 1.0f);
}

void PortBoard::act_for(PortUser user, Mixer& mixer, float gain) noexcept {
    const std::span<Place> places = std::span(m_places).subspan(first_of(user), kPlacesEach);

    // Those that end first: their voices are free for the others.
    for (Place& place : places) {
        const std::uint32_t asked = place.asked.load(std::memory_order_acquire);
        const std::uint32_t over = place.over.load(std::memory_order_relaxed);

        // Nothing is there.
        if (over == asked) {
            continue;
        }

        const bool stopped = place.stopped.load(std::memory_order_acquire) == asked;

        // One it plays is cut; one it never saw is over as well.
        if (stopped && place.seen == asked) {
            mixer.cut_port(place.voice);
        }

        if (stopped || (place.seen == asked && !mixer.port_active(place.voice))) {
            place.over.store(asked, std::memory_order_release);
        }
    }

    // The others start, or change.
    for (Place& place : places) {
        const std::uint32_t asked = place.asked.load(std::memory_order_acquire);

        if (place.over.load(std::memory_order_relaxed) == asked) {
            continue;
        }

        const PortSettings settings = read(place, gain);

        // It plays already.
        if (place.seen == asked) {
            if (settings != place.settings) {
                mixer.set_port(place.voice, settings);
                place.settings = settings;
            }

            continue;
        }

        const std::optional<PortVoice> voice =
            mixer.start_port(bus_of(user), *place.sample.load(std::memory_order_relaxed), settings);

        // Every voice of its bus plays: it is not heard.
        if (!voice) {
            place.over.store(asked, std::memory_order_release);
            continue;
        }

        place.seen = asked;
        place.voice = *voice;
        place.settings = settings;
    }
}

}  // namespace openrac::taunter
