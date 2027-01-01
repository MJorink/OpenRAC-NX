// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The commands and the tick (sequencer.h), as the library on the discs does both.

#include "taunter/sequencer/sequencer.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <utility>
#include <variant>

#include "taunter/control/loaded_bank.h"
#include "taunter/sequencer/grains.h"
#include "taunter/sequencer/volume.h"

namespace openrac::taunter {
namespace {

// The handles of the children: above every sound's and every stream's.
constexpr std::uint32_t kFirstChild = 0x8000'0000;

// Sets the script's asked volume and pan as the library reads them, its words for keeping included.
void read_place(Script& script, std::int32_t volume, std::int32_t pan) noexcept {
    // Below 0 it is a share of 127ths.
    if (volume < 0) {
        script.asked.volume = -kFullVolume * volume / 127;
    } else if (volume != kKeepVolume) {
        script.asked.volume = volume;
    }

    // The sound's own again, or any other but the word for keeping it.
    if (pan == kOwnPan) {
        script.asked.pan = script.own_pan;
    } else if (pan != kKeepPan) {
        script.asked.pan = pan;
    }
}

// Returns what a wave on `target` adds to in `waves`; null for a target there is not.
std::int32_t* added_by(LfoTarget target, Settings& waves) noexcept {
    // The library's four.
    switch (target) {
        case LfoTarget::Volume:
            return &waves.volume;
        case LfoTarget::Pan:
            return &waves.pan;
        case LfoTarget::PitchMod:
            return &waves.pitch_mod;
        case LfoTarget::PitchBend:
            return &waves.pitch_bend;
        case LfoTarget::None:
            return nullptr;
    }

    return nullptr;
}

// Returns the place a pan stands for, as long as nothing says it better: the game works its pans out as degrees
// around the listener, 90 being right. In front there is none: such a sound may be one without a place.
SoundSpot place_of(std::int32_t pan) noexcept {
    const float turn = static_cast<float>(pan) * std::numbers::pi_v<float> / 180.0f;

    return {.placed = pan % 360 != 0, .direction = {std::sin(turn), 0.0f, std::cos(turn)}};
}

}  // namespace

Sequencer::Sequencer(Voices& voices, EventQueue& events, const LibraryRules& rules) noexcept
    : m_events(events),
      m_library(voices, events, *this, rules) {}

// ---- The commands ----

bool Sequencer::act(const Action& action, std::int64_t frame) noexcept {
    // One branch a kind.
    if (const auto* put = std::get_if<PutBank>(&action)) {
        put_bank(*put, frame);
    } else if (const auto* started = std::get_if<PlaySound>(&action)) {
        play(*started, frame);
    } else if (const auto* changed = std::get_if<SetSound>(&action)) {
        set(*changed);
    } else if (const auto* heard = std::get_if<SetHeard>(&action)) {
        if (Script* const script = m_scripts.find(heard->handle)) {
            script->heard = heard->volume;
            m_library.apply_volume(*script);
        }
    } else if (const auto* mode = std::get_if<SetMono>(&action)) {
        m_library.set_mono(mode->mono);
    } else if (const auto* placed = std::get_if<PlaceSound>(&action)) {
        place(*placed);
    } else if (const auto* stopped = std::get_if<StopSound>(&action)) {
        // One that is over is left alone.
        if (Script* const script = m_scripts.find(stopped->handle)) {
            stop(*script, {.quiet = stopped->quiet});
        }
    } else if (std::holds_alternative<StopAll>(action)) {
        m_library.voices().cut_all();
        m_scripts.clear();
        m_children = 0;
    } else if (const auto* volume = std::get_if<SetGroupVolume>(&action)) {
        set_group_volume(*volume);
    } else if (const auto* paused = std::get_if<PauseGroups>(&action)) {
        pause(*paused);
    } else if (const auto* one = std::get_if<PauseSound>(&action)) {
        // As above.
        if (Script* const script = m_scripts.find(one->handle)) {
            pause(*script, one->paused);
        }
    } else if (const auto* number = std::get_if<SetRegister>(&action)) {
        m_library.set_register(number->number, number->value);
    } else if (const auto* afresh = std::get_if<Reset>(&action)) {
        reset(*afresh, frame);
    } else {
        return false;
    }

    return true;
}

void Sequencer::put_bank(const PutBank& put, std::int64_t frame) noexcept {
    // The old bank's sounds go before it does. The loop steps on only past a script that stays.
    for (std::size_t n = 0; n < m_scripts.size();) {
        // Another bank's.
        if (m_scripts[n].slot != put.slot) {
            ++n;
            continue;
        }

        m_library.voices().cut(m_scripts[n].handle);
        remove(n);
    }

    m_banks[put.slot].put(put.bank, frame, m_events);
}

void Sequencer::play(const PlaySound& play, std::int64_t frame) noexcept {
    auto* const bank = static_cast<LoadedBank*>(m_banks[play.slot].object());

    // A sound that plays alone.
    if (bank != nullptr && (bank->contents().sounds[play.sound].flags & assets::kSoundSolo) != 0) {
        stop_copies(bank->contents().sounds[play.sound]);
    }

    Script* const script = bank != nullptr ? m_scripts.add(play.handle) : nullptr;

    // Neither happens while the registry keeps its limits. The game waits for the sound's end, so it
    // has one all the same.
    if (script == nullptr) {
        send_ended(play.handle, frame);
        return;
    }

    const assets::SfxSound& sound = bank->contents().sounds[play.sound];
    const SoundParams& params = play.params;
    // Either word means the sound's own pan when it starts.
    const bool own_pan = params.pan == kOwnPan || params.pan == kKeepPan;

    script->slot = play.slot;
    script->bank = bank;
    script->sound = &sound;
    script->grains = {bank->contents().grains.data() + sound.first_grain, sound.grain_count};
    script->group = sound.volume_group;
    script->own_volume = sound.volume;
    script->own_pan = sound.pan;
    script->asked = {
        .volume = params.volume == kKeepVolume ? kFullVolume : params.volume,
        .pan = own_pan ? sound.pan : params.pan,
        .pitch_mod = params.pitch_mod,
        .pitch_bend = params.pitch_bend,
    };
    script->place = place_of(script->asked.pan);
    script->place.walls = play.walls;
    script->place.blast = play.blast;

    // How far it is, whoever knows; the rest of its place comes with the tick's other sounds.
    if (play.distance > 0.0f) {
        for (float& part : script->place.direction) {
            part *= play.distance;
        }
    }

    // As asked until something changes it; the volume on the library's scale, held from above alone.
    script->now = script->asked;
    script->now.volume = std::min((sound.volume * script->asked.volume) >> 10, 127);
    script->countdown = script->grains.front().delay;
    run_due_grains(*script, m_library);
}

void Sequencer::set(const SetSound& set) noexcept {
    Script* const script = m_scripts.find(set.handle);

    // Over meanwhile.
    if (script == nullptr) {
        return;
    }

    // The volume and the pan go together; the part the mask leaves out is kept.
    if ((set.mask & 7) != 0) {
        ask_place(
            *script,
            (set.mask & 1) != 0 ? set.params.volume : kKeepVolume,
            (set.mask & 6) != 0 ? set.params.pan : kKeepPan
        );

        // The pan is all there is to go by.
        if (!script->placed && (set.mask & 6) != 0) {
            const SoundSpot by_pan = place_of(script->asked.pan);

            script->place.placed = by_pan.placed;
            script->place.direction = by_pan.direction;
            tell_place(*script);
        }
    }

    // The pitch modifier.
    if ((set.mask & 8) != 0) {
        script->asked.pitch_mod = set.params.pitch_mod;
        m_library.apply_pitch(*script);
        for_each_child(*script, [&](Script& child) {
            child.asked.pitch_mod = set.params.pitch_mod;
            m_library.apply_pitch(child);
        });
    }

    // The bend.
    if ((set.mask & 0x10) != 0) {
        bend(*script, set.params.pitch_bend);
    }
}

void Sequencer::place(const PlaceSound& place) noexcept {
    // Over meanwhile, maybe.
    if (Script* const script = m_scripts.find(place.handle)) {
        script->place = {
            .placed = true,
            .direction = place.direction,
            .walls = place.walls,
            // It began as one, or not.
            .blast = script->place.blast,
        };
        script->placed = true;
        tell_place(*script);
        for_each_child(*script, [&](Script& child) {
            child.place = script->place;
            child.placed = true;
            tell_place(child);
        });
    }
}

void Sequencer::tell_place(const Script& script) noexcept {
    VoiceTable& voices = m_library.voices();

    const SoundSpot spot = m_library.spot_of(script);

    for_each_voice(voices.of(script.handle), [&voices, &spot](std::size_t voice) {
        voices.voices().set_place(voice, spot);
    });
}

void Sequencer::pause(const PauseGroups& pause) noexcept {
    // The sounds there are; one that starts later plays, whatever its group.
    for (std::size_t n = 0; n < m_scripts.size(); ++n) {
        Script& script = m_scripts[n];

        // The masks have 32 bits. A group past them wraps as in the library's own shift.
        const std::uint32_t bit = 1u << (script.group & 31);

        // A group stop releases each matching sound, including a child in its own group.
        if ((pause.stop & bit) != 0) {
            if (script.paused) {
                m_library.resume(script);
            }

            m_library.finish(script);
            continue;
        }

        // A child pauses and resumes with the one that started it.
        if (script.parent != 0) {
            continue;
        }

        if ((pause.pause & bit) != 0 && !script.paused) {
            this->pause(script, true);
        } else if ((pause.resume & bit) != 0 && script.paused) {
            this->pause(script, false);
        }
    }
}

void Sequencer::set_group_volume(const SetGroupVolume& set) noexcept {
    m_library.set_group_volume(set.group, set.volume);
    apply_group_volume(set.group);
}

void Sequencer::apply_group_volume(std::size_t group) noexcept {
    for (std::size_t n = 0; n < m_scripts.size(); ++n) {
        const Script& script = m_scripts[n];

        // One of the group that plays.
        if (script.group == static_cast<int>(group) && !script.paused) {
            m_library.apply_group_volume(script);
        }
    }
}

std::uint32_t Sequencer::groups_sounding() noexcept {
    std::uint32_t groups = 0;

    for (std::size_t n = 0; n < m_scripts.size(); ++n) {
        const Script& script = m_scripts[n];

        // The library lets go of the voices of a sound that is stopped: they are nobody's then, and no group's.
        if (!script.paused && !script.stopping && m_library.voices().of(script.handle) != 0) {
            groups |= 1u << (script.group & 31);
        }
    }

    return groups;
}

void Sequencer::duck(std::uint32_t groups, const Duckers& duckers) noexcept {
    for (std::size_t group = 0; group < kVolumeGroups; ++group) {
        if ((groups >> group & 1) != 0) {
            m_library.set_duck(group, duckers.gain(group));
            apply_group_volume(group);
        }
    }
}

void Sequencer::reset(const Reset& reset, std::int64_t frame) noexcept {
    m_library.reset();
    m_scripts.clear();
    m_children = 0;
    m_since_tick = 0;
    m_next_child = 0;
    m_epoch = reset.epoch;

    // Every bank goes back, now that nothing plays from it.
    for (ObjectSlot& bank : m_banks) {
        bank.put(nullptr, frame, m_events);
    }
}

void Sequencer::add_to(Checksum& sum) const noexcept {
    sum.add(m_since_tick);
    sum.add(m_next_child);
    m_library.add_to(sum);

    // In the order they run.
    for (std::size_t n = 0; n < m_scripts.size(); ++n) {
        m_library.add_to(sum, m_scripts[n]);
    }
}

// ---- The tick ----

std::size_t Sequencer::advance(std::size_t frames, std::int64_t end) noexcept {
    // A tick comes before the frame it is due at.
    if (m_since_tick == 0) {
        m_library.count_tick();

        // Every script, in the order they started. The loop steps on only past one that stays.
        for (std::size_t n = 0; n < m_scripts.size();) {
            // Over, and silent.
            if (tick(m_scripts[n])) {
                // The game knows nothing of a child.
                if (m_scripts[n].parent == 0) {
                    send_ended(m_scripts[n].handle, end);
                }

                remove(n);
            } else {
                ++n;
            }
        }
    }

    const std::size_t until_tick = std::min(frames, kFramesPerTick - m_since_tick);

    m_since_tick = (m_since_tick + until_tick) % kFramesPerTick;

    return until_tick;
}

bool Sequencer::tick(Script& script) noexcept {
    // It was started in this very tick.
    if (script.parent != 0 && script.born == m_library.ticks()) {
        return false;
    }

    // A paused sound's waves stand still too.
    if (!script.paused) {
        tick_waves(script);
    }

    // It is over once its last voice is.
    if (script.done) {
        return script.children == 0 && m_library.voices().of(script.handle) == 0;
    }

    // A paused script waits.
    if (!script.paused) {
        --script.countdown;
        run_due_grains(script, m_library);
    }

    return false;
}

void Sequencer::tick_waves(Script& script) noexcept {
    // Each of the four, in order: a random one draws its numbers here.
    for (Lfo& lfo : script.lfos) {
        const std::optional<std::int32_t> moved = lfo.tick(m_library.random());

        std::int32_t* const added = added_by(lfo.target(), script.waves);

        // It does not move on this tick, or not to anywhere new. Of two waves on one target the last
        // counts, as in the library.
        if (!moved || added == nullptr || *added == *moved) {
            continue;
        }

        *added = *moved;

        // The voices hear of it in one of two ways.
        if (lfo.target() == LfoTarget::Volume || lfo.target() == LfoTarget::Pan) {
            m_library.apply_volume(script);
        } else {
            m_library.apply_pitch(script);
        }
    }
}

void Sequencer::remove(std::size_t n) noexcept {
    const std::uint32_t parent = m_scripts[n].parent;

    m_scripts.remove(n);

    // One the game started.
    if (parent == 0) {
        return;
    }

    --m_children;

    // It may have gone before, with the bank.
    if (Script* const script = m_scripts.find(parent)) {
        --script->children;
    }
}

// ---- Sounds that others start ----

void Sequencer::start_child(Script& parent, const assets::ChildSoundParams& params) noexcept {
    const auto& sounds = parent.bank->contents().sounds;

    // A silent sound starts none, nor does one that was stopped for another's sake; and a damaged
    // bank may name one there is not.
    if (parent.quiet || parent.own_volume == 0
        || static_cast<std::size_t>(params.sound_id) >= sounds.size()) {
        return;
    }

    const assets::SfxSound& sound = sounds[static_cast<std::size_t>(params.sound_id)];
    // The volume first: each may draw a random number.
    const std::int32_t own_volume = m_library.child_value(parent, params.volume, 0);
    const std::int32_t own_pan = m_library.child_value(parent, params.pan, 360);
    const std::int32_t volume = parent.asked.volume * parent.own_volume / 127;

    // Nothing to play, or too many of it.
    if (sound.grain_count == 0 || !make_room(sound, volume)) {
        return;
    }

    // It plays alone.
    if ((sound.flags & assets::kSoundSolo) != 0) {
        stop_copies(sound);
    }

    // One that starts itself would go on for ever.
    Script* const added =
        m_children < kMostChildren ? m_scripts.add(kFirstChild | m_next_child) : nullptr;

    if (added == nullptr) {
        m_library.unsupported(Unsupported::ChildSound, parent);
        return;
    }

    Script& child = *added;

    m_next_child = (m_next_child + 1) % kFirstChild;
    ++m_children;
    ++parent.children;
    child.slot = parent.slot;
    child.bank = parent.bank;
    child.sound = &sound;
    child.grains = {parent.bank->contents().grains.data() + sound.first_grain, sound.grain_count};
    child.group = sound.volume_group;
    child.own_volume = own_volume;
    child.own_pan = own_pan;
    child.parent = parent.handle;
    child.born = m_library.ticks();
    child.place = parent.place;
    child.placed = parent.placed;
    child.registers = parent.registers;
    child.asked = {
        .volume = volume,
        .pan = parent.asked.pan,
        .pitch_mod = parent.asked.pitch_mod,
        .pitch_bend = parent.asked.pitch_bend,
    };
    child.now = child.asked;
    child.now.volume = std::min((own_volume * volume) >> 10, 127);
    child.countdown = child.grains.front().delay;
    run_due_grains(child, m_library);
}

void Sequencer::stop_children(const Script& parent, std::int32_t sound) noexcept {
    for_each_child(parent, [&](Script& child) {
        // The library stops one again and again until it is gone, and only the first stop is one
        // that lasts.
        if (child.sound - parent.bank->contents().sounds.data() == sound) {
            stop(child, {.force = true});
        }
    });
}

void Sequencer::become(Script& script, std::int32_t sound) noexcept {
    const auto& sounds = script.bank->contents().sounds;

    // As in start_child().
    if (static_cast<std::size_t>(sound) >= sounds.size()
        || sounds[static_cast<std::size_t>(sound)].grain_count == 0
        || !make_room(sounds[static_cast<std::size_t>(sound)], script.asked.volume)) {
        script.stop_due = true;
        return;
    }

    const assets::SfxSound& next = sounds[static_cast<std::size_t>(sound)];

    m_library.voices().cut(script.handle);
    script.sound = &next;
    script.grains = {script.bank->contents().grains.data() + next.first_grain, next.grain_count};
    script.group = next.volume_group;
    script.own_volume = next.volume;
    script.own_pan = next.pan;
    script.picking = false;
    // The step after this grain leads to the first.
    script.next = -1;
}

bool Sequencer::make_room(const assets::SfxSound& sound, std::int32_t volume) noexcept {
    // The registry's rules (Registry::make_room), for the sounds it does not start.
    constexpr std::uint16_t kLimited = 0x08;
    constexpr std::uint16_t kQuieterYields = 0x10;
    constexpr std::uint16_t kOlderYields = 0x20;

    // It has no limit.
    if ((sound.flags & kLimited) == 0 || sound.instance_limit <= 0) {
        return true;
    }

    Script* weakest = nullptr;
    int count = 0;

    // Every copy, the oldest first but for children.
    for (std::size_t n = 0; n < m_scripts.size(); ++n) {
        Script& script = m_scripts[n];

        if (script.sound != &sound) {
            continue;
        }

        ++count;

        if (weakest == nullptr
            || ((sound.flags & kQuieterYields) != 0
                && script.asked.volume < weakest->asked.volume)) {
            weakest = &script;
        }
    }

    // There is room.
    if (count < sound.instance_limit) {
        return true;
    }

    const bool yields = ((sound.flags & kQuieterYields) != 0 && weakest->asked.volume < volume)
                        || (sound.flags & kOlderYields) != 0;

    if (yields) {
        stop(*weakest, {.quiet = true});
    }

    return yields;
}

void Sequencer::stop_copies(const assets::SfxSound& sound) noexcept {
    // It starts nothing, so there are no more of them meanwhile.
    for (std::size_t n = 0; n < m_scripts.size(); ++n) {
        if (m_scripts[n].sound == &sound) {
            stop(m_scripts[n], {.quiet = true});
        }
    }
}

// ---- What a sound's children go along with ----

void Sequencer::stop(Script& script, const Stop& how) noexcept {
    const bool force = std::exchange(script.stopping, true) || how.force;

    for_each_child(script, [&](Script& child) {
        stop(child, {.force = force, .quiet = how.quiet});
    });
    m_library.finish(script);
    script.quiet = script.quiet || how.quiet;

    // What is for a stop, once.
    if (!force) {
        (void)run_stopped_grains(script, m_library);
    }
}

void Sequencer::bend(Script& script, std::int32_t bend) noexcept {
    for_each_child(script, [&](Script& child) { this->bend(child, bend); });
    script.asked.pitch_bend = bend;
    m_library.apply_pitch(script);
}

void Sequencer::pause(Script& script, bool paused) noexcept {
    for_each_child(script, [&](Script& child) { pause(child, paused); });

    // As it is already, maybe.
    if (script.paused == paused) {
        return;
    }

    if (paused) {
        m_library.pause(script);
    } else {
        m_library.resume(script);
    }
}

void Sequencer::ask_place(Script& script, std::int32_t volume, std::int32_t pan) noexcept {
    read_place(script, volume, pan);
    m_library.apply_volume(script);
    for_each_child(script, [&](Script& child) {
        ask_place(child, script.asked.volume * script.own_volume / 127, pan);
    });
}

void Sequencer::send_ended(std::uint32_t handle, std::int64_t frame) noexcept {
    m_events.send({.kind = EventKind::Ended, .handle = handle, .frame = frame, .epoch = m_epoch});
}

}  // namespace openrac::taunter
