// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "mixer.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

namespace openrac::voice {

const Source* Scene::find(std::uint32_t session) const {
    if (!revision || !local || !session || session == local) {
        return nullptr;
    }
    for (const auto& source : sources) {
        if (source.session == session && source.volume > 0
            && (!teams || (team >= 0 && team == source.team))) {
            return &source;
        }
    }
    return nullptr;
}

void Mixer::Speaker::release() {
    session = 0;
    cut = silent = true;
    points = {};
    place = 0;
    turn = 0;
    until = 0;
    jitter = {};
    fade = count = offset = 0;
    previous = peak = 0;
    decoder.reset();
}

bool Mixer::accept(const Scene& scene, Bytes message, std::int64_t now) {
    if (message.size() <= 12 || message.size() > 362
        || read32(message.subspan(4)) != scene.revision) {
        return false;
    }
    const auto session = read32(message);
    const auto* source = scene.find(session);
    const auto opus = message.subspan(12);
    if (!source || !Decoder::duration(opus)) {
        return false;
    }
    Speaker* target = nullptr;
    for (auto& speaker : speakers_) {
        if (speaker.session == session && speaker.revision == scene.revision) {
            target = &speaker;
            break;
        }
        if (!target
            && (!speaker.session || now - speaker.last >= 400
                || (speaker.revision != scene.revision && !speaker.departed(scene)))) {
            target = &speaker;
        }
    }
    if (!target) {
        return false;
    }
    if (target->session != session || target->revision != scene.revision) {
        target->release();
        target->session = session;
        target->revision = scene.revision;
        target->private_team = scene.teams;
        target->listener = scene.local;
    }
    const auto sequence = read32(message.subspan(8));
    if (!target->jitter.add(sequence, opus, now)) {
        return false;
    }
    target->arrived(sequence, now);
    target->source = *source;
    target->last = now;
    return true;
}

// Only a missing roster member can fade. A blocked player is still in the room.
bool Mixer::Speaker::departed(const Scene& scene) const {
    // Keep the decoded tail private to the original listener and team.
    if (!scene.revision || revision == scene.revision || scene.local != listener
        || private_team != scene.teams || (private_team && scene.team != source.team)) {
        return false;
    }

    return std::ranges::none_of(scene.sources, [this](const Source& peer) {
        return peer.session == session;
    });
}

// Never play across audience boundaries. A departed source can finish only a 20 ms
// ramp from the already decoded tail. Mute and a team switch cut immediately.
bool Mixer::Speaker::allowed(const Scene& scene, const Source*& current) {
    current = scene.find(session);
    if (current && revision != scene.revision) {
        release();
        return false;
    }
    if (current) {
        source = *current;
        return true;
    }
    if (!departed(scene)) {
        release();
        return false;
    }
    if (!fade) {
        fade = 2 * kBlock;
        // What the engine has is older than the ramp, which begins now.
        cut = true;
    }
    return true;
}

// What a sample of 1 is in 16 bits.
constexpr float kFullScale = 32'767.F;

bool Mixer::Speaker::ready(std::int64_t now) {
    if (!fade && offset >= count) {
        Decoded fresh{};

        count = jitter.pull(now, decoder, fresh);
        offset = 0;

        for (std::size_t n = 0; n < static_cast<std::size_t>(count); ++n) {
            const float sample = std::isfinite(fresh[n]) ? std::clamp(fresh[n], -1.F, 1.F) : 0;

            decoded[n] = static_cast<std::int16_t>(std::lround(sample * kFullScale));
        }
    }
    return fade || count;
}

float Mixer::Speaker::next() {
    if (offset < count) {
        previous = static_cast<float>(decoded[static_cast<std::size_t>(offset++)]) / kFullScale;
    } else if (!fade) {
        // When departure splits a frame boundary, ramp the last sample to silence.
        previous = 0;
    }
    float sample = previous;
    peak = std::max(peak, std::abs(sample));
    if (fade) {
        sample *= static_cast<float>(fade) / (2 * kBlock);
        --fade;
    }
    return sample;
}

// Mix one block, using only the decoded tail for a departing speaker.
void Mixer::Speaker::mix(const Scene& scene, std::int64_t now, Stereo& out) {
    if (!session) {
        return;
    }
    // About half the displayed level after six 10 ms blocks without a new peak.
    peak *= .89F;
    const Source* current = nullptr;
    if (!allowed(scene, current)) {
        return;
    }
    if (!ready(now)) {
        previous = 0;
        // Keep this speaker's learned delay across pauses. An idle slot is
        // available to another speaker after 400 ms.
        return;
    }
    Mono mono{};
    for (auto& sample : mono) {
        sample = next();
    }
    Stereo stereo{};
    spatial.render(scene.listener, source, mono, stereo);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] += std::clamp(stereo[i] * source.volume, -.65F, .65F);
    }
    if (!current && !fade) {
        release();
    }
}

void Drift::packet(float ahead) {
    // The first second says what the delay is, the network's own unrest in it.
    constexpr int kLearn = 25;
    if (packets_ < kLearn) {
        ++packets_;
        usual_ += (ahead - usual_) / static_cast<float>(packets_);
        ahead_ = usual_;
        return;
    }
    // Two or three seconds, so that one late packet says nothing. 20 ms off is the most there is.
    ahead_ += (ahead - ahead_) / 64;
    speed_ = 1 + std::clamp((ahead_ - usual_) / 20, -1.F, 1.F) * kMost;
}

void Mixer::Speaker::arrived(std::uint32_t sequence, std::int64_t now) {
    if (turn != jitter.turn()) {
        turn = jitter.turn();
        drift.begin();
        delay = jitter.active_delay();
    }
    // Before it plays there is nothing to measure by; nor without the engine.
    if (!jitter.playing() || until <= 0) {
        return;
    }
    if (delay != jitter.active_delay()) {
        drift.longer(static_cast<float>(jitter.active_delay() - delay));
        delay = jitter.active_delay();
    }
    const double with_engine = std::max(until - static_cast<double>(now), 0.0);
    drift.packet(
        static_cast<float>(with_engine)
        + static_cast<float>((count - offset) * 1000) / static_cast<float>(kRate)
        + static_cast<float>(jitter.before(sequence))
    );
}

std::size_t Mixer::Speaker::read(std::int64_t now, std::span<float> out) {
    for (std::size_t n = 0; n < out.size(); ++n) {
        // On to the samples around the place.
        while (place >= 1) {
            if (offset >= count && ((!pressed && jitter.awaits()) || !ready(now))) {
                return n;
            }
            std::shift_left(points.begin(), points.end(), 1);
            points[3] = next();
            place -= 1;
        }
        // A curve through four points; at a sample itself it is that sample.
        const auto& [a, b, c, d] = points;
        const float slope = (c - a) / 2;
        const float bend = a - 2.5F * b + 2 * c - d / 2;
        const float turn_back = (d - a) / 2 + 1.5F * (b - c);
        out[n] = ((turn_back * place + bend) * place + slope) * place + b;
        place += drift.speed();
    }
    return out.size();
}

void Mixer::Speaker::feed(
    const Scene& scene, std::int64_t now, taunter::ChatSound& sound, std::size_t slot
) {
    const Source* current = nullptr;
    const bool heard = session && allowed(scene, current);
    peak *= .89F;
    if (std::exchange(cut, false)) {
        sound.cut(slot);
    }
    if (!heard) {
        return;
    }
    std::size_t wanted = sound.wanted(slot);
    if (wanted) {
        taken = now;
    } else if (now - taken >= 100) {
        // Nobody plays it: there is no device. What waits is too old by now.
        sound.cut(slot);
        taken = now;
        return;
    }
    const auto place_now = place_of(scene.listener, source);
    // A packet that is late has until the next turn, as long as the engine has enough to get there.
    // A packet is as long as four turns, but for the few samples its first curve and the drift take.
    constexpr std::size_t enough = kBlock - 16;
    pressed = false;
    // A fade is 20 ms, whatever the engine wants.
    while (wanted || fade) {
        Mono mono{};
        const auto part = fade ? std::min<std::size_t>(static_cast<std::size_t>(fade), mono.size())
                               : std::min(wanted, mono.size());
        const auto made = read(now, std::span(mono).first(part));
        if (made) {
            sound.push(slot, {std::span(mono).first(made), place_now, source.volume, silent});
            silent = false;
        }
        wanted -= std::min<std::size_t>(wanted, made);
        if (made < part && !pressed) {
            if (sound.queued(slot) >= enough) {
                break;
            }
            pressed = true;
        } else if (made < part) {
            // The end of a stretch of speech. The next begins from silence.
            previous = 0;
            points = {};
            place = 1;
            silent = true;
            break;
        }
    }
    until = static_cast<double>(now)
            + static_cast<double>(sound.queued(slot)) * 1000 / static_cast<double>(kRate);
    if (!current && !fade) {
        release();
        // The ramp is still to be heard.
        cut = false;
    }
}

void Mixer::feed(const Scene& scene, std::int64_t now, taunter::ChatSound& sound) {
    sound.set_volume(scene.gain);
    for (std::size_t slot = 0; slot < speakers_.size(); ++slot) {
        speakers_[slot].feed(scene, now, sound, slot);
    }
}

void Mixer::render(const Scene& scene, std::int64_t now, Stereo& output) {
    output.fill(0);
    for (auto& speaker : speakers_) {
        speaker.mix(scene, now, output);
    }
    for (float& sample : output) {
        sample = std::clamp(sample, -.8F, .8F) * scene.gain;
    }
}

std::array<std::uint32_t, kVoices> Mixer::speaking(std::int64_t now) const {
    std::array<std::uint32_t, kVoices> result{};
    for (std::size_t i = 0; i < speakers_.size(); ++i) {
        const auto& speaker = speakers_[i];
        if (now - speaker.last < 250) {
            result[i] = speaker.session;
        }
    }
    return result;
}

// Slot order stays fixed for the life of a decoder, including its jitter delay.
std::array<float, kVoices> Mixer::levels() const {
    std::array<float, kVoices> peaks{};
    for (std::size_t i = 0; i < speakers_.size(); ++i) {
        peaks[i] = speakers_[i].peak;
    }
    return peaks;
}

}  // namespace openrac::voice
