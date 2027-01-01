// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What scripts share and do to their voices (library.h), as the library on the discs
// does it: after OpenGOAL's 989snd (game/sound/989snd, ISC License, Copyright (c) 2020-2026 OpenGOAL Team) and, where that
// leaves something open, the discs' own.

#include "taunter/sequencer/library.h"

#include <algorithm>
#include <cstdlib>
#include <optional>

#include "taunter/dsp/noise.h"
#include "taunter/sequencer/pitch.h"
#include "taunter/sequencer/volume.h"

namespace openrac::taunter {
namespace {

// The highest volume a sound's settings come to.
constexpr std::int32_t kLoudest = 127;

// Returns the script's volume and pan, from what is asked, its own volume and the waves.
Place place_of(const Script& script) noexcept {
    const std::int32_t asked = script.heard < 0 ? script.asked.volume : script.heard;
    const std::int32_t volume = (asked * script.own_volume) >> 10;

    return {
        std::clamp(volume + script.waves.volume, 0, kLoudest),
        wrap_degrees(script.asked.pan + script.waves.pan),
    };
}

}  // namespace

Library::Library(
    Voices& voices, EventQueue& events, Family& family, const LibraryRules& rules
) noexcept
    : m_voices(voices),
      m_events(events),
      m_family(family),
      m_rules(rules) {
    m_group_volumes.fill(kFullVolume);
    m_ducks.fill(1.0f);
}

void Library::reset() noexcept {
    m_voices.cut_all();
    m_random = Random{};
    m_registers.fill(0);
    m_mono = false;
    m_group_volumes.fill(kFullVolume);
    m_ducks.fill(1.0f);
    m_ticks = 0;
    m_unsupported.fill(0);
}

void Library::add_to(Checksum& sum) const noexcept {
    sum.add(m_random.state());

    for (const std::int8_t value : m_registers) {
        sum.add(static_cast<std::uint8_t>(value));
    }
}

void Library::add_to(Checksum& sum, const Script& script) const noexcept {
    // Its place in its grains, how loud the game wants it, and what it was told. How loud it is heard here is this
    // computer's alone.
    for (const std::int64_t value : {
             std::int64_t{script.handle},
             std::int64_t{script.next},
             std::int64_t{script.countdown},
             std::int64_t{script.to_run},
             std::int64_t{script.to_skip},
             std::int64_t{script.asked.volume},
             std::int64_t{script.children},
             std::int64_t{script.done} | std::int64_t{script.paused} << 1
                 | std::int64_t{script.stopping} << 2 | std::int64_t{script.quiet} << 3,
         }) {
        sum.add(static_cast<std::uint64_t>(value));
    }

    sum.add(m_voices.of(script.handle));
}

// ---- Tones ----

void Library::start_tone(Script& script, const assets::Tone& tone) noexcept {
    const Place place = place_of(script);

    script.now.volume = place.volume;
    script.now.pan = place.pan;

    // It was stopped for another's sake.
    if (script.quiet) {
        return;
    }

    // A value below 0 names a register. The volume is looked up first: each may draw a random number.
    const int volume =
        std::max(tone.volume < 0 ? register_value(script, tone.volume, 0) : tone.volume, 0);
    const int pan = wrap_degrees(tone.pan < 0 ? register_value(script, tone.pan, 360) : tone.pan);
    const std::optional<std::size_t> voice = m_voices.choose(tone.priority);

    // The tone is left out, as the library leaves it out.
    if (!voice) {
        unsupported(Unsupported::NoVoice, script);
        return;
    }

    VoiceUse& use = m_voices.use(*voice);

    use = {
        .sound = script.handle,
        .started = m_ticks,
        .priority = tone.priority,
        .tone = tone,
        .volume = volume,
        .pan = pan,
        .sides = sides(script, volume, pan),
    };
    m_voices.voices().start(
        *voice,
        {.bank = *script.bank,
         .tone = tone,
         .group = script.group,
         .speed = speed_of(script, tone),
         .place = spot_of(script)}
    );
    m_voices.voices().set_gain(*voice, gains_in_group(script, use.sides));
}

std::array<std::int16_t, 2> Library::sides(
    const Script& script, std::int32_t volume, std::int32_t pan
) const noexcept {
    const bool narrows = (script.sound->flags & assets::kSoundNarrows) != 0;

    // Its own way with the volumes, in mono too.
    if (m_rules.separate_volumes) {
        return separate_sides(
            script.heard < 0 ? script.asked.volume : script.heard,
            script.own_volume,
            script.waves.volume,
            {volume, script.now.pan + (narrows ? narrowed(pan, script.asked.volume) : pan)},
            m_mono,
            m_rules.squares_every_volume
        );
    }

    // Nothing of a pan is left.
    if (m_mono) {
        return both_sides_of(script.now.volume, volume);
    }

    return sides_of(
        {script.now.volume, script.now.pan},
        {volume, narrows ? narrowed(pan, script.asked.volume) : pan},
        m_rules.squares_pan
    );
}

SoundSpot Library::spot_of(const Script& script) const noexcept {
    SoundSpot spot = script.place;

    spot.placed = spot.placed && !m_mono;

    return spot;
}

float Library::speed_of(const Script& script, const assets::Tone& tone) noexcept {
    // The bend moves noise by 32 notes at most, half its range.
    if ((tone.flags & assets::kToneNoise) != 0) {
        return noise_speed(tone.center_note + script.now.pitch_bend * 32 / 0x7FFF);
    }

    return audio::tone_speed(tone, script.now.pitch_bend, script.now.pitch_mod);
}

std::int32_t Library::child_value(
    const Script& script, std::int32_t selector, std::int32_t scale
) noexcept {
    // What it says, but for a volume's sign and size.
    if (selector >= 0) {
        return scale == 0 ? std::min(selector, kLoudest) : selector;
    }

    // A random one, from the same range as a tone's.
    if (selector == -5) {
        return scale == 0 ? m_random.next() & kLoudest : m_random.next() % scale;
    }

    const std::int32_t held = std::min(std::abs(register_value(script, selector, 0)), kLoudest);

    return scale == 0 ? held : held * scale / kLoudest;
}

std::int32_t Library::register_value(
    const Script& script, std::int32_t selector, std::int32_t scale
) noexcept {
    // A random number is drawn from the range as it is; the library's volumes go one higher.
    if (selector == -5) {
        return scale == 0 ? m_random.next() & kLoudest : m_random.next() % scale;
    }

    // -1 is the first of the script's own four, -6 the first global one; one there is not is the last.
    const auto last = static_cast<std::int32_t>(m_registers.size()) - 1;

    const std::int32_t value =
        selector >= -4 ? script.registers[static_cast<std::size_t>(-selector - 1)]
                       : m_registers[static_cast<std::size_t>(std::min(-selector - 6, last))];

    return scale == 0 ? value : scale * value / kLoudest;
}

std::int8_t& Library::reg(Script& script, std::int32_t which) noexcept {
    // -1 is the first of the global ones.
    if (which < 0) {
        const auto last = static_cast<std::int32_t>(m_registers.size()) - 1;

        return m_registers[static_cast<std::size_t>(std::min(-which - 1, last))];
    }

    const auto last = static_cast<std::int32_t>(script.registers.size()) - 1;

    return script.registers[static_cast<std::size_t>(std::min(which, last))];
}

void Library::unsupported(Unsupported what, const Script& script) noexcept {
    // The first of a kind is news; the rest are only counted, or they would take the queue's room.
    if (m_unsupported[static_cast<std::size_t>(what)]++ == 0) {
        m_events.send(
            {.kind = EventKind::Unsupported,
             .handle = script.handle,
             .amount = static_cast<std::uint32_t>(what)}
        );
    }
}

// ---- A script's voices ----

void Library::release_voices(const Script& script) noexcept {
    for_each_voice(m_voices.of(script.handle), [this](std::size_t voice) {
        m_voices.voices().release(voice);
    });
}

void Library::mute_voices(const Script& script) noexcept {
    for_each_voice(m_voices.of(script.handle), [this](std::size_t voice) {
        VoiceUse& use = m_voices.use(voice);

        // Group changes and resume reuse the sides, which script changes rebuild from the tone's volume.
        use.volume = 0;
        use.sides = {};
        m_voices.voices().release(voice);
        m_voices.voices().set_gain(voice, {0.0f, 0.0f});
    });
}

void Library::finish(Script& script) noexcept {
    script.done = true;
    release_voices(script);
}

void Library::pause(Script& script) noexcept {
    script.paused = true;

    // Their samples and envelopes stay where they are.
    for_each_voice(m_voices.of(script.handle), [this](std::size_t voice) {
        m_voices.voices().pause(voice);
    });
}

void Library::resume(Script& script) noexcept {
    script.paused = false;

    // Whatever was set meanwhile is heard now.
    for_each_voice(m_voices.of(script.handle), [&](std::size_t voice) {
        const VoiceUse& use = m_voices.use(voice);

        m_voices.voices()
            .resume(voice, gains_in_group(script, use.sides), speed_of(script, use.tone));
    });
}

std::array<float, 2> Library::gains_in_group(
    const Script& script, const std::array<std::int16_t, 2>& sides
) const noexcept {
    // A group outside the library has no master volume or ducker.
    const auto group = static_cast<std::size_t>(script.group);
    const bool known = group < kVolumeGroups;
    const auto master = known ? m_group_volumes[group] : kFullVolume;
    const float duck = known ? m_ducks[group] : 1.0f;

    if (m_rules.separate_volumes) {
        const float full = static_cast<float>(master) / kFullVolume;
        const float gain = full * full * duck / 32768.0f;

        return {sides[0] * gain, sides[1] * gain};
    }

    const auto gains = gains_of(sides, master);

    return {gains[0] * duck, gains[1] * duck};
}

void Library::set_group_volume(std::size_t group, std::int32_t volume) noexcept {
    m_group_volumes[group] = volume;
}

void Library::apply_group_volume(const Script& script) noexcept {
    for_each_voice(m_voices.of(script.handle), [&](std::size_t voice) {
        m_voices.voices().set_gain(voice, gains_in_group(script, m_voices.use(voice).sides));
    });
}

void Library::apply_volume(Script& script) noexcept {
    const Place place = place_of(script);

    // Nothing comes of the change.
    if (!m_rules.separate_volumes && place.volume == script.now.volume
        && place.pan == script.now.pan) {
        return;
    }

    script.now.volume = place.volume;
    script.now.pan = place.pan;

    for_each_voice(m_voices.of(script.handle), [&](std::size_t voice) {
        VoiceUse& use = m_voices.use(voice);

        use.sides = sides(script, use.volume, use.pan);
    });

    // A paused one gets it when it goes on.
    if (!script.paused) {
        apply_group_volume(script);
    }
}

void Library::apply_pitch(Script& script) noexcept {
    script.now.pitch_mod = script.asked.pitch_mod + script.waves.pitch_mod;
    script.now.pitch_bend = std::clamp<std::int32_t>(
        script.asked.pitch_bend + script.waves.pitch_bend, -0x8000, 0x7FFF
    );

    // A paused one gets it when it goes on.
    if (script.paused) {
        return;
    }

    for_each_voice(m_voices.of(script.handle), [&](std::size_t voice) {
        m_voices.voices().set_speed(voice, speed_of(script, m_voices.use(voice).tone));
    });
}

}  // namespace openrac::taunter
