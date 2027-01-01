// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How loud a tone is from its start to its end: the attack, the decay, the sustain, and the release. The
// console's sound processor has it in two 16-bit fields and whole steps (documented: psx-spx, "SPU
// ADSR"); here it is a level from 0 to 1 and what a frame does to it.

#pragma once

#include <algorithm>
#include <cstdint>

namespace openrac::taunter {

// The console's full level in its own steps.
constexpr float kFullLevelSteps = 32767.0f;
// At this level a fall is over: the console's whole steps reach 0 there, 90 dB down.
constexpr float kSilentLevel = 1.0f / 32768.0f;
// From this level on an exponential rise takes a quarter of its step.
constexpr float kSlowLevel = 0x6000 / kFullLevelSteps;

// What one frame does to the level in one phase: times `factor`, and plus `step`.
struct EnvelopeMotion {
    float factor = 1.0f;  // Below 1 in an exponential fall.
    float step = 0.0f;    // In any other motion; below 0 it falls.
    bool slows =
        false;  // True for an exponential rise: a quarter of the step from three quarters on.
};

// A tone's whole envelope, read from its two fields once.
struct EnvelopeShape {
    EnvelopeMotion attack;       // From 0 up to 1.
    EnvelopeMotion decay;        // Down to the sustain's level.
    float sustain_level = 1.0f;  // The level the decay ends at.
    EnvelopeMotion sustain;      // Up or down until the release.
    bool sustain_rises = true;   // True unless the sustain falls: one that falls to silence ends.
    EnvelopeMotion release;      // Down to silence.
};

// Reads a tone's two envelope fields.
EnvelopeShape read_envelope(std::uint16_t adsr1, std::uint16_t adsr2);

// One tone's envelope as it plays. A value type; the mixer thread's.
class Envelope {
public:
    // Starts the attack of `shape`, from silence.
    void start(const EnvelopeShape& shape) noexcept;
    // Holds the full level from the first frame on; its release is silence at once. For a sound that has
    // no envelope of its own.
    void hold_full() noexcept;
    // Starts the release, from the level now. One that is over stays so.
    void release() noexcept;
    // Ends it at once.
    void stop() noexcept;
    // Moves on one frame.
    void advance() noexcept;

    // Returns the level, 0 to 1.
    [[nodiscard]] float level() const noexcept { return m_level; }

    // Returns whether it is over: silent for good.
    [[nodiscard]] bool over() const noexcept { return m_phase == Phase::Over; }

private:
    // Where it is.
    enum class Phase : std::uint8_t {
        Attack,
        Decay,
        Sustain,
        Release,
        Over
    };

    // Goes on to `phase`, which moves as `motion`.
    void enter(Phase phase, const EnvelopeMotion& motion) noexcept;

    EnvelopeShape m_shape;        // The tone's.
    EnvelopeMotion m_motion;      // The phase's, from m_shape.
    Phase m_phase = Phase::Over;  // Where it is.
    float m_level = 0.0f;         // The level, 0 to 1.
};

// ---- Here, so that a voice's loop has them in it: they run for every frame ----

inline void Envelope::stop() noexcept {
    m_phase = Phase::Over;
    m_level = 0.0f;
}

inline void Envelope::enter(Phase phase, const EnvelopeMotion& motion) noexcept {
    m_phase = phase;
    m_motion = motion;
}

inline void Envelope::advance() noexcept {
    // Nothing moves any more.
    if (m_phase == Phase::Over) {
        return;
    }

    const bool slowed = m_motion.slows && m_level > kSlowLevel;

    m_level = m_level * m_motion.factor + (slowed ? m_motion.step * 0.25f : m_motion.step);

    // Each phase ends where its target is reached.
    switch (m_phase) {
        case Phase::Attack:
            // Full.
            if (m_level >= 1.0f) {
                m_level = 1.0f;
                enter(Phase::Decay, m_shape.decay);
            }

            break;
        case Phase::Decay:
            // A step past the sustain's level stays there: a fast decay is as loud as on the console.
            if (m_level <= m_shape.sustain_level) {
                enter(Phase::Sustain, m_shape.sustain);
            }

            break;
        case Phase::Sustain:
            m_level = std::clamp(m_level, 0.0f, 1.0f);

            // Fallen to silence it is over, as the library frees such a voice.
            if (!m_shape.sustain_rises && m_level <= kSilentLevel) {
                stop();
            }

            break;
        case Phase::Release:
            // Silent.
            if (m_level <= kSilentLevel) {
                stop();
            }

            break;
        case Phase::Over:
            break;
    }
}

}  // namespace openrac::taunter
