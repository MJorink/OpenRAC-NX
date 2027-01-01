// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The way from the game's memory to the engine (sound_places.h).

#include "program/sound_places.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <vector>

#include "common/env.h"
#include "common/log.h"
#include "game/common/guest_read.h"
#include "game/common/sound_host.h"
#include "game/common/sound_slots.h"
#include "game/common/sound_world.h"
#include "openrac/memory.h"
#include "program/program.h"
#include "taunter/api/effects.h"
#include "taunter/api/engine.h"

#ifdef OPENRAC_FRONTEND
#include "frontend.h"
#endif

namespace openrac::program {

#ifdef OPENRAC_FRONTEND
namespace {

// A mod's sound with a place.
struct ModVoice {
    std::uint32_t voice = 0;  // The engine's.
    ModPlace place;           // Where it is.
    float volume = 1.0f;      // What the mod wants of it.
    float pitch = 1.0f;
};

// What is kept from tick to tick. The game's thread's.
struct Places {
    frontend::SoundView view;  // The camera, and where the game has its sounds and its world.
    std::array<renderer::Vec3, 2> ears{};  // Where the players' cameras are,
    std::size_t players = 1;               // and how many.
    std::vector<ModVoice> mods;            // The mods' sounds that are somewhere.
    host::HeardWorld world;                // What the effects are told.
    std::uint8_t needs = 0;  // What they want to know in this tick (taunter::EffectNeeds).
    std::vector<host::HeardSound> sounds;   // What plays.
    std::vector<taunter::SoundPlace> told;  // The same for the engine.
    std::vector<std::uint32_t>
        taken;                        // The slots the game asked for in this tick (place_of_start).
    std::vector<std::uint32_t> said;  // The handles the log has had,
    taunter::SoundWorld said_world;   // and the world.
};

// Returns them. Made at the first use.
Places& places() {
    static Places made;

    return made;
}

// Returns the game's main memory.
std::span<const std::uint8_t> game_ram() {
    const runtime::Memory& memory = runtime::Memory::get();

    return {memory.base(), memory.ram_size()};
}

// Returns `sound` as the engine is told it, `key` naming it for the lines.
taunter::SoundPlace place_of(const host::HeardSound& sound, std::uint64_t key) {
    Places& all = places();
    taunter::SoundPlace place{.handle = sound.handle, .direction = sound.direction};

    // Two on the screen have no direction in common, but each sound has one who is nearest.
    if (frontend::split_screen()) {
        place.direction = all.world.from_nearest(sound.position);
    }

    if ((all.needs & taunter::kNeedsWalls) != 0 && !sound.through_walls) {
        place.walls = all.world.walls(key, sound.position);
    }

    return place;
}

// Finds where the sound number `number`, which the game starts now, is. The engine's question
// (Engine::ask_places).
bool place_of_start(std::int32_t number, taunter::SoundPlace& place) {
    Places& all = places();
    const std::optional<host::HeardSound> sound =
        host::find_starting_sound(game_ram(), all.view.slots, all.view.state, number, all.taken);

    if (!sound) {
        return false;
    }

    // It has no name yet: its slot will do, among the voices' and the handles'.
    place = place_of(*sound, std::uint64_t{all.taken.back()} << 32);
    place.blast =
        (all.needs & taunter::kNeedsBlasts) != 0 ? all.world.blast_at(sound->position) : 0.0f;

    return true;
}

// Reads the camera, and where the game has its sounds.
void read_view() {
    Places& all = places();

    all.view = frontend::sound_view(game_ram());
    all.ears[0] = all.view.state.camera_position;
    all.players = frontend::split_screen() && all.view.world.second_eye != 0 ? 2 : 1;

    // The second player's.
    for (std::uint32_t n = 0; all.players == 2 && n < 3; ++n) {
        all.ears[1][n] = host::read_guest<float>(game_ram(), all.view.world.second_eye + n * 4);
    }
}

// Returns how loud a mod's sound at `place` is for its distance, 0 to 1, and writes the way there from the camera to
// `spot`.
float mod_spot(const ModPlace& place, taunter::SoundSpot& spot) {
    const Places& all = places();
    float distance = std::numeric_limits<float>::max();

    // From the nearest player.
    for (std::size_t n = 0; n < all.players; ++n) {
        const renderer::Vec3 way{
            place.position[0] - all.ears[n][0],
            place.position[1] - all.ears[n][1],
            place.position[2] - all.ears[n][2],
        };
        const float length = std::sqrt(renderer::dot(way, way));

        // Two have no direction in common: then it is in the middle.
        if (length < distance) {
            distance = length;
            spot.direction = all.players == 1
                                 ? taunter::Direction{
                                       -renderer::dot(way, all.view.state.left),
                                       renderer::dot(way, all.view.state.up),
                                       renderer::dot(way, all.view.state.forward)
                                   }
                                 : taunter::Direction{0.0f, 0.0f, length};
        }
    }

    const float left = std::clamp((place.far - distance) / (place.far - place.near), 0.0f, 1.0f);

    spot.placed = true;

    return left * left;
}

// Tells the engine where the mods' sounds are by now, and forgets those that are over.
void place_mod_sounds() {
    Places& all = places();
    taunter::ModSounds& engine = sound_engine().mods();

    std::erase_if(all.mods, [&engine](const ModVoice& sound) {
        taunter::SoundSpot spot;
        const float gain = mod_spot(sound.place, spot);

        // In stereo there are no places: the volume is all.
        return !engine.place(sound.voice, spot, gain)
               && !engine.set(sound.voice, sound.volume * gain, sound.pitch);
    });
}

// Reads the world for the effects, `needs` as they say.
void read_world(std::uint8_t needs) {
    Places& all = places();

    all.needs = needs;
    all.world.begin(
        game_ram(),
        all.view.world,
        std::span(all.ears).first(all.players),
        1.0f / static_cast<float>(field_rate().hz())
    );

    if ((needs & taunter::kNeedsRoom) != 0) {
        all.world.look_around();
    }
}

// Says in the log what the effects are told of the world, when that is something else than before.
void say_world() {
    Places& all = places();
    const taunter::SoundWorld now = all.world.world();
    const taunter::SoundWorld& before = all.said_world;

    // No effect asks, or it is about the same: a room by a quarter, a blast when it begins.
    if (all.needs == 0
        || (now.underwater == before.underwater && now.stun <= before.stun
            && std::abs(now.closed - before.closed) < 0.25f)) {
        all.said_world.stun = std::min(before.stun, now.stun);
        return;
    }

    all.said_world = now;
    log::info(
        "world of the sound: {:.2f} closed, walls {:.1f} away{}, stunned {:.2f}",
        now.closed,
        now.size,
        now.underwater ? ", under water" : "",
        now.stun
    );
}

// Says in the log where each sound is that is new since the last tick.
void say_places() {
    Places& all = places();

    for (const host::HeardSound& sound : all.sounds) {
        const auto told = all.told.begin() + (&sound - all.sounds.data());

        if (std::ranges::find(all.said, sound.handle) != all.said.end()) {
            continue;
        }

        const auto& [right, up, front] = sound.direction;

        log::info(
            "place of sound {:08x}{}: ({:.1f}, {:.1f}, {:.1f}), {:.1f} away: {:.1f} right, {:.1f} "
            "up, {:.1f} front{}",
            sound.handle,
            sound_engine().sounds().playing(sound.handle) ? "" : " (over)",
            sound.position[0],
            sound.position[1],
            sound.position[2],
            std::sqrt(right * right + up * up + front * front),
            right,
            up,
            front,
            told->walls > 0.0f ? ", behind a wall" : ""
        );
    }

    say_world();

    all.said.clear();

    for (const host::HeardSound& sound : all.sounds) {
        all.said.push_back(sound.handle);
    }
}

}  // namespace

void place_sounds() {
    static const bool say = env::flag(env::Var::SoundLog);
    taunter::Engine& engine = sound_engine();
    const std::uint8_t needs = g_window ? engine.effects_need() : std::uint8_t{0};
    Places& all = places();

    // The mods' are somewhere whatever the game's sounds want.
    if (!all.mods.empty()) {
        read_view();
        place_mod_sounds();
    }

    // The last effect that asked was turned off.
    if (needs == 0 && all.needs != 0) {
        engine.ask_places(nullptr);
        engine.set_world({});
        all.world.clear();
        all.needs = 0;
    }

    // In stereo without effects the game's own pan is all.
    if (!g_window || (!say && needs == 0 && !engine.wants_places())) {
        return;
    }

    read_view();
    host::read_heard_sounds(game_ram(), all.view.slots, all.view.state, all.sounds);
    all.told.clear();
    all.taken.clear();

    if (needs != 0) {
        read_world(needs);
        engine.set_world(all.world.world());
        engine.ask_places(&place_of_start);
    }

    for (const host::HeardSound& sound : all.sounds) {
        all.told.push_back(place_of(sound, sound.handle));
    }

    engine.place_sounds(all.told);

    if (say) {
        say_places();
    }
}

void sound_blast(const float* position, float size) {
    Places& all = places();

    if (position == nullptr || (all.needs & taunter::kNeedsBlasts) == 0) {
        return;
    }

    const renderer::Vec3 at{position[0], position[1], position[2]};

    all.world.blast(at, size);

    if (env::flag(env::Var::SoundLog)) {
        const renderer::Vec3 way = all.world.from_nearest(at);

        log::info("a blast {:.1f} big, {:.1f} away", size, std::sqrt(renderer::dot(way, way)));
    }
}

float voice_walls(std::uint32_t player, const float* position) {
    Places& all = places();

    if ((all.needs & taunter::kNeedsWalls) == 0) {
        return 0.0f;
    }

    // Among the handles, which have no such bit.
    return all.world
        .walls((std::uint64_t{1} << 63) | player, {position[0], position[1], position[2]});
}

std::uint32_t mod_sound_play_at(
    int sound, const ModPlace& place, float volume, float pitch, bool loop
) {
    Places& all = places();
    taunter::SoundSpot spot;

    read_view();
    const float gain = mod_spot(place, spot);
    const std::uint32_t voice =
        sound_engine().mods().play_at(sound, {volume, pitch, loop}, spot, gain);

    if (voice != 0) {
        all.mods.push_back({voice, place, volume, pitch});
    }

    return voice;
}

int mod_sound_move(std::uint32_t voice, const float* position) {
    Places& all = places();
    const auto found = std::ranges::find(all.mods, voice, &ModVoice::voice);

    // Over, or never anywhere.
    if (found == all.mods.end() || !sound_engine().mods().set(voice, -1.0f, 1.0f)) {
        return 0;
    }

    // Heard with the next tick.
    std::copy_n(position, found->place.position.size(), found->place.position.begin());

    return 1;
}

int mod_sound_effect(std::uint32_t voice, int effect, float amount) {
    return sound_engine().mods().set_effect(voice, effect, amount) ? 1 : 0;
}

int mod_sound_set(std::uint32_t voice, float volume, float pitch) {
    Places& all = places();
    const auto found = std::ranges::find(all.mods, voice, &ModVoice::voice);

    // One that is nowhere, or only asked for.
    if (found == all.mods.end() || volume < 0.0f) {
        return sound_engine().mods().set(voice, volume, pitch) ? 1 : 0;
    }

    found->volume = volume;
    found->pitch = pitch;
    taunter::SoundSpot spot;
    const float gain = mod_spot(found->place, spot);
    // As in place_mod_sounds(): with places the engine has the distance by itself.
    const bool places_known = sound_engine().mods().place(voice, spot, gain);

    return sound_engine().mods().set(voice, places_known ? volume : volume * gain, pitch) ? 1 : 0;
}
#else
void place_sounds() {}

std::uint32_t mod_sound_play_at(
    int /*sound*/, const ModPlace& /*place*/, float /*volume*/, float /*pitch*/, bool /*loop*/
) {
    return 0;
}

int mod_sound_move(std::uint32_t /*voice*/, const float* /*position*/) {
    return 0;
}

int mod_sound_effect(std::uint32_t /*voice*/, int /*effect*/, float /*amount*/) {
    return 0;
}

int mod_sound_set(std::uint32_t /*voice*/, float /*volume*/, float /*pitch*/) {
    return 0;
}

void sound_blast(const float* /*position*/, float /*size*/) {}

float voice_walls(std::uint32_t /*player*/, const float* /*position*/) {
    return 0.0f;
}
#endif

}  // namespace openrac::program
