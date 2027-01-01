// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Who has which voice (voices.h).

#include "taunter/sequencer/voices.h"

namespace openrac::taunter {

VoiceSet VoiceTable::of(std::uint32_t sound) const noexcept {
    VoiceSet found = 0;

    // Each voice that was started for the sound and has not ended.
    for (std::size_t voice = 0; voice < kGameVoices; ++voice) {
        // A voice that ended keeps its last use, which counts no more.
        if (m_uses[voice].sound == sound && m_voices.active(voice)) {
            found |= VoiceSet{1} << voice;
        }
    }

    return found;
}

std::optional<std::size_t> VoiceTable::choose(int priority) const noexcept {
    std::optional<std::size_t> best;

    // The first free one ends the search.
    for (std::size_t voice = 0; voice < kGameVoices; ++voice) {
        // A free voice costs nothing.
        if (!m_voices.active(voice)) {
            return voice;
        }

        const VoiceUse& use = m_uses[voice];

        // Nothing is taken from a higher priority.
        if (use.priority > priority) {
            continue;
        }

        // The lowest priority, and of equal ones the one that has played longest; the first voice
        // where those are equal too.
        if (!best || use.priority < m_uses[*best].priority
            || (use.priority == m_uses[*best].priority && use.started < m_uses[*best].started)) {
            best = voice;
        }
    }

    return best;
}

void VoiceTable::cut(std::uint32_t sound) noexcept {
    for_each_voice(of(sound), [this](std::size_t voice) {
        m_voices.cut(voice);
        m_uses[voice].sound = 0;
    });
}

void VoiceTable::cut_all() noexcept {
    // Those that have ended too, which changes nothing.
    for (std::size_t voice = 0; voice < kGameVoices; ++voice) {
        m_voices.cut(voice);
        m_uses[voice] = VoiceUse{};
    }
}

}  // namespace openrac::taunter
