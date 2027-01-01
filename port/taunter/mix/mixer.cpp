// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mixer (mixer.h).

#include "taunter/mix/mixer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <numeric>

#include "taunter/control/loaded_bank.h"

namespace openrac::taunter {
namespace {

static_assert(
    std::accumulate(kPortShares.begin(), kPortShares.end(), std::size_t{0}) == kPortVoices
);

// Returns the number of the first of `bus`'s voices among the port's.
constexpr std::size_t first_of(Bus bus) noexcept {
    std::size_t first = 0;

    // The shares before it.
    for (std::size_t n = 0; n < static_cast<std::size_t>(bus); ++n) {
        first += kPortShares[n];
    }

    return first;
}

// How long a sound takes to a new place: the length of a tick at 60 a second, so that it is on its way all the time
// and in none of them steps.
constexpr std::int32_t kMove = 800;
// What a sound in the middle of the two front sides is, with the power of one.
constexpr Pan kFromMiddle{
    .gain = {std::numbers::sqrt2_v<float> / 2.0f, std::numbers::sqrt2_v<float> / 2.0f}
};

// Writes the middle of `sides`, interleaved stereo, to `mono`.
void middle_of(std::span<const float> sides, std::span<float> mono) noexcept {
    for (std::size_t n = 0; n < mono.size(); ++n) {
        mono[n] = (sides[n * 2] + sides[n * 2 + 1]) / 2.0f;
    }
}

// Returns the bus whose share the port's voice `place` is of.
constexpr Bus bus_of_port(std::size_t place) noexcept {
    std::size_t bus = 0;

    // The share it is in.
    for (std::size_t end = kPortShares[0]; place >= end; end += kPortShares[bus]) {
        ++bus;
    }

    return static_cast<Bus>(bus);
}

}  // namespace

Mixer::Mixer(const std::array<Bus, kVolumeGroups>& buses, const Resampler& resampler)
    : m_resampler(resampler),
      m_game_resampler(resampler),
      m_wanted_filter(resampler.filter()),
      m_wanted_game_filter(resampler.filter()),
      m_group_buses(buses),
      m_effects(effect_rows(), kGameVoices + kPortVoices, false) {
    // An atomic has no fill.
    for (std::atomic<float>& volume : m_wanted) {
        volume.store(1.0f, std::memory_order_relaxed);
    }
}

// ---- The game's voices ----

bool Mixer::active(std::size_t voice) const noexcept {
    return m_game[voice].active();
}

void Mixer::start(std::size_t voice, const ToneStart& start) noexcept {
    // Of the sound it is taken from.
    leave_game(voice, kStolenFade);

    // It has no sample.
    if ((start.tone.flags & assets::kToneNoise) != 0) {
        m_game[voice].start_noise(start.speed, start.bank.envelope(start.tone));
    } else {
        m_game[voice]
            .start(start.bank.sample(start.tone), start.speed, start.bank.envelope(start.tone));
    }

    m_routes[voice] = {
        .bus = group_bus(start.group),
        .reverb = (start.tone.flags & assets::kToneToReverb) != 0,
        // Such a tone without the flag above is not heard at all: the discs have a few, the console
        // plays them so.
        .dry = (start.tone.flags & assets::kToneReverbOnly) == 0,
        .place = start.place,
    };
    m_effects.start(voice);
    aim(voice, 0);
}

void Mixer::release(std::size_t voice) noexcept {
    m_game[voice].release();
}

void Mixer::cut(std::size_t voice) noexcept {
    leave_game(voice, kCutFade);
    m_game[voice].cut();
}

void Mixer::set_gain(std::size_t voice, std::array<float, 2> gain) noexcept {
    m_game[voice].set_gain(gain, kGainRamp);
}

void Mixer::set_speed(std::size_t voice, float speed) noexcept {
    m_game[voice].set_speed(speed);
}

void Mixer::set_place(std::size_t voice, const SoundSpot& place) noexcept {
    const bool before = has_place(voice);

    m_routes[voice].place = place;

    // It leaves the bus for its place: from the middle, where such a sound is.
    if (!before && has_place(voice)) {
        m_placed[voice].begin(kFromMiddle);
    }

    aim(voice, kMove);
}

void Mixer::pause(std::size_t voice) noexcept {
    leave_game(voice, kPauseFade);
    m_game[voice].set_gain({});
    m_game[voice].set_speed(0.0f);
}

void Mixer::resume(std::size_t voice, std::array<float, 2> gain, float speed) noexcept {
    m_game[voice].set_gain(gain, kPauseFade);
    m_game[voice].set_speed(speed);
}

// ---- What is left of a sound ----

void Mixer::leave_voice(const Voice& voice, const Route& route, std::int32_t frames) noexcept {
    // In a hold it is silent already; or there is nothing to hear.
    if (!leaves() || !voice.audible()) {
        return;
    }

    NextFrames next;
    const std::span<float> part = next.first(frames);

    // A copy plays on.
    Voice(voice).add_to(m_game_resampler, part);

    if (route.dry) {
        leave(route.bus, part);
    }

    // It is heard there as well.
    if (route.reverb) {
        m_send_tails[static_cast<std::size_t>(route.bus)].add(part);
    }
}

void Mixer::leave_game(std::size_t voice, std::int32_t frames) noexcept {
    // On its bus, or in its place.
    if (has_place(voice)) {
        leave_placed(voice, frames);
        return;
    }

    // Through the effects it had. Where it goes on later, they come in again with it.
    if (m_effects.at(EffectPlace::Sounds) && leaves() && m_game[voice].audible()
        && m_routes[voice].dry) {
        const auto bus = static_cast<std::size_t>(m_routes[voice].bus);
        NextFrames next;
        const std::span<float> part = next.first(frames);
        Voice copy = m_game[voice];

        run_with_effects(copy, voice, part, true);
        m_tails[bus].add(part);

        if (m_routes[voice].reverb) {
            m_send_tails[bus].add(part);
        }

        return;
    }

    leave_voice(m_game[voice], m_routes[voice], frames);
}

void Mixer::leave_placed(std::size_t voice, std::int32_t frames) noexcept {
    // As leave_voice() has it.
    if (!leaves() || !m_game[voice].audible()) {
        return;
    }

    NextFrames next;

    std::array<float, static_cast<std::size_t>(kPauseFade)> samples{};
    const std::span<float> mono = std::span(samples).first(static_cast<std::size_t>(frames));
    const bool reverb = m_routes[voice].reverb;
    const std::span<float> send = reverb ? next.first(frames) : std::span<float>();
    Voice copy = m_game[voice];

    run_placed(copy, voice, mono, send, true);
    m_field->leave(m_placed[voice], mono);

    // It is heard there as well.
    if (reverb) {
        m_send_tails[static_cast<std::size_t>(m_routes[voice].bus)].add(send);
    }
}

// ---- Places ----

void Mixer::set_layout(Layout layout) noexcept {
    // As it was.
    if (!m_field->set_layout(layout)) {
        return;
    }

    // Each voice from where it is, at once: another layout comes with a new device, or by the player's hand.
    for (std::size_t n = 0; n < kGameVoices; ++n) {
        aim(n, 0);
    }

    for (std::size_t n = 0; n < kPortVoices; ++n) {
        aim_port(n, 0);
    }
}

bool Mixer::has_place(std::size_t voice) const noexcept {
    // The effects' bus alone: the field has its volume.
    return m_field->layout() != Layout::Stereo && m_routes[voice].place.placed
           && m_routes[voice].dry && m_routes[voice].bus == Bus::Effects;
}

void Mixer::aim(std::size_t voice, std::int32_t frames) noexcept {
    if (!has_place(voice)) {
        return;
    }

    Pan pan = pan_here(m_field->layout(), m_routes[voice].place.direction);

    // As loud as the game has it, whatever a voice of the chat would be.
    for (float& gain : pan.gain) {
        gain /= std::sqrt(kPlacedPower);
    }

    m_placed[voice].go_to(pan, frames);
}

void Mixer::run_with_effects(
    Voice& source, std::size_t voice, std::span<float> out, bool last
) noexcept {
    std::ranges::fill(out, 0.0f);
    source.add_to(m_game_resampler, out);
    m_effects.sound(voice, SoundKind::Game, m_routes[voice].place, out, last);
}

void Mixer::run_placed(
    Voice& source, std::size_t voice, std::span<float> mono, std::span<float> send, bool last
) noexcept {
    std::array<float, Feeds::kRoom * 2> samples{};
    const std::span<float> sides = std::span(samples).first(mono.size() * 2);

    // The reverb hears it as it is heard.
    if (m_effects.at(EffectPlace::Sounds)) {
        run_with_effects(source, voice, sides, last);

        for (std::size_t n = 0; n < send.size(); ++n) {
            send[n] += sides[n];
        }
    } else {
        source.add_to(m_game_resampler, sides, send);
    }

    // The game's pan is in the two gains; the power of both together is how loud it wants the sound.
    const std::array<float, 2> gain = source.gains();
    const float sum = gain[0] + gain[1];
    const float share = sum > 0.0f ? std::sqrt(gain[0] * gain[0] + gain[1] * gain[1]) / sum : 1.0f;

    for (std::size_t n = 0; n < mono.size(); ++n) {
        mono[n] = (sides[n * 2] + sides[n * 2 + 1]) * share;
    }
}

void Mixer::hold() noexcept {
    // The game's voices.
    for (std::size_t n = 0; n < kGameVoices; ++n) {
        // One that is silent already comes back as it is.
        if (m_game[n].audible()) {
            leave_game(n, kPauseFade);
            m_game[n].fade_in(kPauseFade);
        }
    }

    // The port's, a bus's share after the other.
    for (std::size_t b = 0, n = 0; b < kBuses; ++b) {
        for (const std::size_t end = n + kPortShares[b]; n < end; ++n) {
            // The menu's play on: it is what holds the game.
            if (m_port[n].audible() && static_cast<Bus>(b) != Bus::Menu) {
                leave_port(n, static_cast<Bus>(b), kPauseFade);
                m_port[n].fade_in(kPauseFade);
            }
        }
    }

    // And what the effects have of their own.
    if (m_effects.at(EffectPlace::Sounds)) {
        NextFrames next;
        const std::span<float> part = next.first(kPauseFade);

        m_effects.finish_sounds(part);
        leave(Bus::Effects, part);
    }

    m_held = true;
}

// ---- The port's voices ----

std::optional<PortVoice> Mixer::start_port(
    Bus bus, const Sample& sample, const PortSettings& settings
) noexcept {
    const std::size_t first = first_of(bus);

    // The bus's own share, and no other's.
    for (std::size_t n = first; n < first + kPortShares[static_cast<std::size_t>(bus)]; ++n) {
        // The first that is free.
        if (!m_port[n].active()) {
            m_port[n].start(&sample, settings.speed);
            m_port[n].set_speed(settings.speed, Voice::kMostPortSpeed);
            m_port[n].set_gain(settings.gain);
            m_port_settings[n] = settings;
            m_effects.start(kGameVoices + n);
            aim_port(n, 0);

            return PortVoice{static_cast<std::uint32_t>(n), ++m_port_uses[n]};
        }
    }

    return std::nullopt;
}

void Mixer::set_port(const PortVoice& voice, const PortSettings& settings) noexcept {
    // Late: it may be another's by now.
    if (!port_active(voice)) {
        return;
    }

    m_port[voice.place].set_gain(settings.gain, kGainRamp);
    m_port[voice.place].set_speed(settings.speed, Voice::kMostPortSpeed);
    PortSettings& now = m_port_settings[voice.place];
    const bool moves = now.placed;

    // Another effect begins where it is, by no amount yet.
    if (settings.effect != now.effect && settings.effect >= 0) {
        m_effects.start(kGameVoices + voice.place);
        m_effects.one(
            kGameVoices + voice.place, static_cast<std::size_t>(settings.effect), 0.0f, {}, false
        );
    }

    now = settings;
    aim_port(voice.place, moves ? kMove : 0);
}

void Mixer::cut_port(const PortVoice& voice) noexcept {
    // The same.
    if (port_active(voice)) {
        leave_port(voice.place, bus_of_port(voice.place), kCutFade);
        m_port[voice.place].cut();
    }
}

bool Mixer::port_active(const PortVoice& voice) const noexcept {
    return m_port_uses[voice.place] == voice.use && m_port[voice.place].active();
}

void Mixer::aim_port(std::size_t voice, std::int32_t frames) noexcept {
    const PortSettings& settings = m_port_settings[voice];

    if (!settings.placed) {
        return;
    }

    Pan pan = pan_here(m_field->layout(), settings.direction);

    // Straight ahead it is as loud as one without a place.
    for (float& gain : pan.gain) {
        gain *= settings.reach / std::sqrt(kPlacedPower);
    }

    m_port_placed[voice].go_to(pan, frames);
}

void Mixer::run_port(Voice& source, std::size_t voice, std::span<float> out, bool last) noexcept {
    const PortSettings& settings = m_port_settings[voice];

    std::ranges::fill(out, 0.0f);
    source.add_to(m_resampler, out);

    if (settings.effect >= 0) {
        m_effects.one(
            kGameVoices + voice,
            static_cast<std::size_t>(settings.effect),
            settings.amount,
            out,
            last
        );
    }
}

void Mixer::leave_port(std::size_t voice, Bus bus, std::int32_t frames) noexcept {
    // In a hold it is silent already; or there is nothing to hear.
    if (!leaves() || !m_port[voice].audible()) {
        return;
    }

    NextFrames next;
    const std::span<float> part = next.first(frames);
    Voice copy = m_port[voice];

    run_port(copy, voice, part, true);

    if (!m_port_settings[voice].placed) {
        leave(bus, part);
        return;
    }

    std::array<float, static_cast<std::size_t>(kPauseFade)> samples{};
    const std::span<float> mono = std::span(samples).first(static_cast<std::size_t>(frames));

    middle_of(part, mono);
    m_field->leave(m_port_placed[voice], mono);
}

void Mixer::mix_port(std::size_t voice, std::size_t bus, std::size_t frames) noexcept {
    const PortSettings& settings = m_port_settings[voice];

    // As nearly all of them.
    if (!settings.placed && settings.effect < 0) {
        m_port[voice].add_to(m_resampler, m_buses[bus].use());
        return;
    }

    std::array<float, kMostFrames * 2> samples;
    const std::span<float> sides = std::span(samples).first(frames * 2);

    run_port(m_port[voice], voice, sides, false);

    if (!settings.placed) {
        const std::span<float> out = m_buses[bus].use();

        for (std::size_t n = 0; n < sides.size(); ++n) {
            out[n] += sides[n];
        }

        return;
    }

    std::array<float, kMostFrames> middle;
    const std::span<float> mono = std::span(middle).first(frames);

    middle_of(sides, mono);
    m_port_placed[voice].add_to(mono, m_field->feeds());
    m_field->use();
}

// ---- The mix ----

std::size_t Mixer::game_voices() const noexcept {
    return static_cast<std::size_t>(std::ranges::count_if(m_game, [](const Voice& voice) {
        return voice.active();
    }));
}

void Mixer::clear(std::size_t frames) noexcept {
    // Written only where something is added.
    for (BusBuffer& buffer : m_buses) {
        buffer.clear(frames);
    }

    for (BusBuffer& buffer : m_sends) {
        buffer.clear(frames);
    }

    m_reverb_send.clear(frames);
    m_field->begin(frames);
    m_effects.begin(frames);
    follow(m_game_resampler, m_wanted_game_filter);
    follow(m_resampler, m_wanted_filter);
}

void Mixer::follow(Resampler& resampler, const std::atomic<Filter>& wanted) noexcept {
    const Filter filter = wanted.load(std::memory_order_relaxed);

    // The player's other choice.
    if (filter != resampler.filter()) {
        resampler = m_filters[filter == Filter::Original ? 1 : 0];
    }
}

void Mixer::add_tails() noexcept {
    // Bus by bus.
    for (std::size_t b = 0; b < kBuses; ++b) {
        if (!m_tails[b].empty()) {
            m_tails[b].take(m_buses[b].use());
        }

        // What the reverb is to get of them.
        if (!m_send_tails[b].empty()) {
            m_send_tails[b].take(m_sends[b].use());
        }
    }
}

void Mixer::mix_held(std::size_t frames) noexcept {
    constexpr auto kMenu = static_cast<std::size_t>(Bus::Menu);

    clear(frames);
    add_tails();

    // The menu's share alone.
    for (std::size_t n = first_of(Bus::Menu); n < first_of(Bus::Menu) + kPortShares[kMenu]; ++n) {
        if (m_port[n].active()) {
            m_port[n].add_to(m_resampler, m_buses[kMenu].use());
        }
    }
}

void Mixer::mix_game(std::size_t voice, std::size_t frames) noexcept {
    const Route& route = m_routes[voice];
    const auto on = static_cast<std::size_t>(route.bus);

    // Heard through the reverb, or nowhere: it plays all the same, and holds its voice.
    if (!route.dry) {
        NextFrames nowhere;

        m_game[voice].add_to(
            m_game_resampler,
            route.reverb ? m_sends[on].use() : nowhere.first(static_cast<std::int32_t>(frames))
        );
        return;
    }

    const std::span<float> dry = m_buses[on].use();
    const std::span<float> send = route.reverb ? m_sends[on].use() : std::span<float>();

    // The voice is run once, and what it gives goes to both.
    if (!m_effects.at(EffectPlace::Sounds)) {
        m_game[voice].add_to(m_game_resampler, dry, send);
        return;
    }

    std::array<float, kMostFrames * 2> samples;
    const std::span<float> changed = std::span(samples).first(frames * 2);

    run_with_effects(m_game[voice], voice, changed, false);

    for (std::size_t n = 0; n < changed.size(); ++n) {
        dry[n] += changed[n];
    }

    for (std::size_t n = 0; n < send.size(); ++n) {
        send[n] += changed[n];
    }
}

void Mixer::mix(std::size_t frames) noexcept {
    clear(frames);
    add_tails();

    // The game's voices, in order: the sum's last bit depends on it.
    for (std::size_t n = 0; n < kGameVoices; ++n) {
        // Most are silent most of the time.
        if (!m_game[n].active()) {
            continue;
        }

        const auto on = static_cast<std::size_t>(m_routes[n].bus);

        // From its place, never in stereo.
        if (has_place(n)) {
            std::array<float, kMostFrames> samples{};
            const std::span<float> mono = std::span(samples).first(frames);

            run_placed(
                m_game[n], n, mono, m_routes[n].reverb ? m_sends[on].use() : std::span<float>()
            );
            m_placed[n].add_to(mono, m_field->feeds());
            m_field->use();
            continue;
        }

        mix_game(n, frames);
    }

    // The port's, a bus's share after the other.
    for (std::size_t b = 0, n = 0; b < kBuses; ++b) {
        // Every voice of the share.
        for (const std::size_t end = n + kPortShares[b]; n < end; ++n) {
            // Those that play.
            if (m_port[n].active()) {
                mix_port(n, b, frames);
            }
        }
    }

    // What the effects on them have of their own.
    if (m_effects.at(EffectPlace::Sounds)) {
        m_effects.finish_sounds(m_buses[static_cast<std::size_t>(Bus::Effects)].use());
    }
}

void Mixer::change_music() noexcept {
    BusBuffer& music = m_buses[static_cast<std::size_t>(Bus::Music)];
    BusBuffer& said = m_buses[static_cast<std::size_t>(Bus::Speech)];

    // The effect goes on without music too, and is where it should be when that begins.
    if (!m_effects.at(EffectPlace::Music)) {
        return;
    }

    // What the player turned off is not heard, and nothing makes way for it.
    const bool speaks = said.used() && volume(Bus::Speech) > 0.0f;

    m_effects.music(music.use(), speaks ? said.frames() : std::span<float>(), m_music_down);
}

void Mixer::sum_bus(std::size_t bus, std::span<float> out, std::span<float> around) noexcept {
    const float wanted = m_wanted[bus].load(std::memory_order_relaxed);
    const bool placed = static_cast<Bus>(bus) == Bus::Effects && m_field->used();

    // Nothing is on it: there is no way to go for its volume either.
    if (!m_buses[bus].used() && !m_sends[bus].used() && !placed) {
        m_volumes[bus] = Ramp(wanted);
        return;
    }

    if (m_volumes[bus].target() != wanted) {
        m_volumes[bus].go_to(wanted, kGainRamp);
    }

    if (m_buses[bus].used()) {
        add(m_buses[bus].frames(), m_volumes[bus], out);
    }

    // The sounds with a place are effects too.
    if (placed) {
        m_field->finish(m_volumes[bus], out, around);
    }

    // What it sends is a part of what is on it, or a tone for the reverb alone.
    if (m_sends[bus].used()) {
        add(m_sends[bus].frames(), m_volumes[bus], m_reverb_send.use());
    }

    m_volumes[bus].skip(static_cast<std::int32_t>(out.size() / 2));
}

void Mixer::sum(std::span<float> out, std::span<float> around) noexcept {
    std::ranges::fill(out, 0.0f);
    change_music();
    m_menu_left = m_effects.at(EffectPlace::World);

    // The buses, in their own order.
    for (std::size_t b = 0; b < kBuses; ++b) {
        if (!m_menu_left || static_cast<Bus>(b) != Bus::Menu) {
            sum_bus(b, out, around);
        }
    }
}

void Mixer::finish(std::span<float> out, std::span<float> around) noexcept {
    // As nearly always.
    if (!m_menu_left) {
        return;
    }

    m_effects.world(out, around);
    sum_bus(static_cast<std::size_t>(Bus::Menu), out, around);
}

void Mixer::add(std::span<const float> frames, Ramp volume, std::span<float> out) noexcept {
    // As it is, as nearly always; the sum is then the same as without volumes, bit for bit.
    if (volume.still() && volume.now() == 1.0f) {
        for (std::size_t n = 0; n < out.size(); ++n) {
            out[n] += frames[n];
        }

        return;
    }

    // Frame by frame.
    for (std::size_t n = 0; n < out.size(); n += 2) {
        const float level = volume.next();

        out[n] += frames[n] * level;
        out[n + 1] += frames[n + 1] * level;
    }
}

}  // namespace openrac::taunter
