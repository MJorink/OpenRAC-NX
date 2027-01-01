// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Reads the game's table of sounds (sound_slots.h).

#include "game/common/sound_slots.h"

#include <algorithm>
#include <cmath>

#include "game/common/guest_read.h"

namespace openrac::host {
namespace {

// The handle of a sound the library was asked for and has not answered.
constexpr std::uint32_t kPending = 0xFFFF'FFFF;

// Reads the sound of the slot at `slot`, whatever its handle. Returns nothing for one without a place.
std::optional<HeardSound> read_slot(
    std::span<const std::uint8_t> ram,
    const SoundSlots& slots,
    const GameState& state,
    std::uint32_t slot
) {
    const auto flags = read_guest<std::uint32_t>(ram, slot + slots.flags);

    // Heard from the middle.
    if ((flags & slots.from_middle) != 0 || (flags & slots.placed) != slots.placed) {
        return std::nullopt;
    }

    const renderer::Vec3 position{
        read_guest<float>(ram, slot + slots.position),
        read_guest<float>(ram, slot + slots.position + 4),
        read_guest<float>(ram, slot + slots.position + 8),
    };
    const renderer::Vec3 way{
        position[0] - state.camera_position[0],
        position[1] - state.camera_position[1],
        position[2] - state.camera_position[2],
    };
    const float length = std::sqrt(renderer::dot(way, way));

    // The largest level is a few thousand units wide.
    if (!(length < 100'000.0f)) {
        return std::nullopt;
    }

    const auto definition = read_guest<std::uint32_t>(ram, slot + slots.definition);
    const auto kinds = read_guest<std::uint8_t>(ram, definition + slots.kinds);

    return HeardSound{
        .handle = read_guest<std::uint32_t>(ram, slot + slots.handle),
        .position = position,
        .direction =
            {-renderer::dot(way, state.left),
             renderer::dot(way, state.up),
             renderer::dot(way, state.forward)},
        .through_walls = (flags & slots.full_volume) != 0 || (kinds & slots.through_walls) != 0,
    };
}

}  // namespace

void read_heard_sounds(
    std::span<const std::uint8_t> ram,
    const SoundSlots& slots,
    const GameState& state,
    std::vector<HeardSound>& sounds
) {
    sounds.clear();

    // Slot by slot; none for a game whose table is not known.
    for (std::uint32_t n = 0; n < slots.count; ++n) {
        const std::uint32_t slot = slots.address + n * slots.stride;
        const auto handle = read_guest<std::uint32_t>(ram, slot + slots.handle);

        // Free, or not started yet.
        if (handle == 0 || handle == kPending) {
            continue;
        }

        if (const std::optional<HeardSound> sound = read_slot(ram, slots, state, slot)) {
            sounds.push_back(*sound);
        }
    }
}

std::optional<HeardSound> find_starting_sound(
    std::span<const std::uint8_t> ram,
    const SoundSlots& slots,
    const GameState& state,
    std::int32_t number,
    std::vector<std::uint32_t>& taken
) {
    // The game asks for them slot by slot.
    for (std::uint32_t n = 0; n < slots.count; ++n) {
        const std::uint32_t slot = slots.address + n * slots.stride;
        const auto definition = read_guest<std::uint32_t>(ram, slot + slots.definition);

        // Another's, or asked for before.
        if (read_guest<std::uint8_t>(ram, slot + slots.state) != slots.starting
            || read_guest<std::uint32_t>(ram, slot + slots.handle) != kPending || definition == 0
            || read_guest<std::int16_t>(ram, definition + slots.number) != number
            || std::ranges::find(taken, slot) != taken.end()) {
            continue;
        }

        taken.push_back(slot);

        std::optional<HeardSound> sound = read_slot(ram, slots, state, slot);

        // The library gives it a handle only now.
        if (sound) {
            sound->handle = 0;
        }

        return sound;
    }

    return std::nullopt;
}

}  // namespace openrac::host
