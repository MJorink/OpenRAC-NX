// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What waits for the mixer (waiting_commands.h), and which command makes which other needless. All
// of it acts before the mixer renders another frame, or nearly so: a value that was replaced would
// not have been heard.

#include "taunter/control/waiting_commands.h"

#include <algorithm>
#include <set>
#include <utility>

namespace openrac::taunter {
namespace {

// Lets `later` go over `first`: what its mask names, the rest as it was.
void merge(SetSound& first, const SetSound& later) {
    // Bit 0 is the volume.
    if ((later.mask & 1) != 0) {
        first.params.volume = later.params.volume;
    }

    // Bits 1 and 2 are the pan.
    if ((later.mask & 6) != 0) {
        first.params.pan = later.params.pan;
    }

    // Bit 3 is the pitch modifier.
    if ((later.mask & 8) != 0) {
        first.params.pitch_mod = later.params.pitch_mod;
    }

    // Bit 4 is the pitch bend.
    if ((later.mask & 0x10) != 0) {
        first.params.pitch_bend = later.params.pitch_bend;
    }

    first.mask |= later.mask;
}

// Lets `later` go over `first`: the last word on each group counts.
void merge(PauseGroups& first, const PauseGroups& later) {
    first.stop |= later.stop;
    first.pause = ((first.pause & ~later.resume) | later.pause) & ~first.stop;
    first.resume = ((first.resume & ~later.pause) | later.resume) & ~first.stop;
}

// Lets `later` go over `first`. Returns the effect the mixer now never sees, or null.
LentObject* merge(SetReverb& first, const SetReverb& later) {
    // The effect that waits is the one the later command means.
    if (later.keep) {
        first.depth = later.depth;
        first.feedback = later.feedback;

        return nullptr;
    }

    return std::exchange(first, later).effect;
}

// Returns the sound `action` is for, or 0 for one that is for no single sound.
std::uint32_t sound_of(const Action& action) {
    // A play names the sound it starts.
    if (const auto* play = std::get_if<PlaySound>(&action)) {
        return play->handle;
    }

    // A change names the sound it changes.
    if (const auto* set = std::get_if<SetSound>(&action)) {
        return set->handle;
    }

    if (const auto* heard = std::get_if<SetHeard>(&action)) {
        return heard->handle;
    }

    // So does a place.
    if (const auto* place = std::get_if<PlaceSound>(&action)) {
        return place->handle;
    }

    // And a pause of its own.
    if (const auto* pause = std::get_if<PauseSound>(&action)) {
        return pause->handle;
    }

    const auto* stop = std::get_if<StopSound>(&action);

    return stop != nullptr ? stop->handle : 0;
}

// Returns the stream `action` is for, or 0 for one that is for none.
std::uint32_t stream_of(const Action& action) {
    return std::visit(
        [](const auto& a) -> std::uint32_t {
            // Those that name one.
            if constexpr (requires { a.stream; }) {
                return a.stream;
            } else {
                return 0;
            }
        },
        action
    );
}

// Whether `action` pauses one sound or one stream, or lets it go on.
bool pauses_one(const Action& action) {
    return std::holds_alternative<PauseSound>(action)
           || std::holds_alternative<PauseStream>(action);
}

// Whether `later` sets the very thing `first` does, so that it can take its place.
bool same_target(const Action& first, const Action& later) {
    // A glide after the reverb was set moves on from there; the other way round the set rules.
    if (std::holds_alternative<GlideReverb>(first) && std::holds_alternative<SetReverb>(later)) {
        return true;
    }

    // Different kinds have nothing in common.
    if (first.index() != later.index()) {
        return false;
    }

    // A group's volume is that group's alone.
    if (const auto* volume = std::get_if<SetGroupVolume>(&first)) {
        return volume->group == std::get_if<SetGroupVolume>(&later)->group;
    }

    // So is a register's value.
    if (const auto* number = std::get_if<SetRegister>(&first)) {
        return number->number == std::get_if<SetRegister>(&later)->number;
    }

    // So is a ducker.
    if (const auto* ducker = std::get_if<SetDucker>(&first)) {
        return ducker->index == std::get_if<SetDucker>(&later)->index;
    }

    // A second change, a second stop, or a second pause, of the same sound.
    if (std::holds_alternative<SetSound>(first) || std::holds_alternative<StopSound>(first)
        || std::holds_alternative<SetHeard>(first) || std::holds_alternative<PlaceSound>(first)
        || std::holds_alternative<PauseSound>(first)) {
        return sound_of(first) == sound_of(later);
    }

    // The same of a stream.
    if (std::holds_alternative<SetStreamVolume>(first) || std::holds_alternative<PauseStream>(first)
        || std::holds_alternative<LockStream>(first)) {
        return stream_of(first) == stream_of(later);
    }

    return std::holds_alternative<SetMono>(first) || std::holds_alternative<SetReverb>(first)
           || std::holds_alternative<GlideReverb>(first) || std::holds_alternative<HoldMusic>(first)
           || std::holds_alternative<SceneTick>(first);
}

}  // namespace

void WaitingCommands::add(const Command& command) {
    const Action& action = command.action;

    // Everything the mixer has goes, and all that waited for it.
    if (std::holds_alternative<Reset>(action)) {
        drop([](const Action&) { return true; });
    } else if (std::holds_alternative<StopAll>(action)) {
        // The sounds go, and an earlier cut with them: this one is for all there are.
        drop([](const Action& a) {
            return sound_of(a) != 0 || std::holds_alternative<StopAll>(a);
        });
        join_pauses();
    } else if (const auto* put = std::get_if<PutBank>(&action); put != nullptr) {
        drop_bank(put->slot);
        join_pauses();
    } else if (const auto* stop = std::get_if<StopStream>(&action); stop != nullptr) {
        const bool never_seen = drop_stream(*stop);

        join_pauses();

        // There is nothing to stop.
        if (never_seen) {
            return;
        }
    } else if (std::holds_alternative<UnlockStreams>(action)) {
        // Nor is any to be locked that waits to be.
        drop([](const Action& a) {
            return std::holds_alternative<LockStream>(a)
                   || std::holds_alternative<UnlockStreams>(a);
        });
    } else if (pauses_one(action)) {
        // The last word on it counts, and in its order: a pause of its group may have come in between.
        drop([&action](const Action& a) { return same_target(a, action); });
        join_pauses();
    } else if (replace(action)) {
        return;
    }

    m_commands.push_back(command);

    // A pause joins the last one, unless a sound was played in between.
    if (std::holds_alternative<PauseGroups>(action)) {
        join_pauses();
    }
}

std::vector<LentObject*> WaitingCommands::take_dropped() {
    return std::exchange(m_dropped, {});
}

bool WaitingCommands::replace(const Action& later) {
    const auto first = std::ranges::find_if(m_commands, [&](const Command& c) {
        return same_target(c.action, later);
    });

    // Nothing waits that this would replace.
    if (first == m_commands.end()) {
        return false;
    }

    // A change of a sound keeps what the new one does not name, and one of the reverb its effect.
    if (auto* set = std::get_if<SetSound>(&first->action)) {
        merge(*set, *std::get_if<SetSound>(&later));
    } else if (auto* reverb = std::get_if<SetReverb>(&first->action)) {
        // It goes back to its owner.
        if (LentObject* const effect = merge(*reverb, *std::get_if<SetReverb>(&later))) {
            m_dropped.push_back(effect);
        }
    } else if (auto* stop = std::get_if<StopSound>(&first->action)) {
        // Made room with, it starts nothing more, whoever stops it again.
        stop->quiet = stop->quiet || std::get_if<StopSound>(&later)->quiet;
    } else {
        first->action = later;
    }

    // The reverb set anew leaves no glide to do.
    if (std::holds_alternative<SetReverb>(later)) {
        const auto rest = std::next(first);

        m_commands.erase(
            std::remove_if(
                rest,
                m_commands.end(),
                [](const Command& c) { return std::holds_alternative<GlideReverb>(c.action); }
            ),
            m_commands.end()
        );
    }

    return true;
}

void WaitingCommands::drop(const std::function<bool(const Action&)>& needless) {
    std::erase_if(m_commands, [&](const Command& c) {
        // The rest stays in its order.
        if (!needless(c.action)) {
            return false;
        }

        // A bank that never got there goes back to its owner.
        if (const auto* put = std::get_if<PutBank>(&c.action); put != nullptr && put->bank) {
            m_dropped.push_back(put->bank);
        }

        // So does a recording.
        if (const auto* play = std::get_if<PlayStream>(&c.action)) {
            m_dropped.push_back(play->track);
        }

        // And so does an effect.
        if (const auto* set = std::get_if<SetReverb>(&c.action); set != nullptr && set->effect) {
            m_dropped.push_back(set->effect);
        }

        return true;
    });
}

void WaitingCommands::drop_bank(std::uint32_t slot) {
    std::set<std::uint32_t> sounds;

    // The sounds of the bank that wait to start. Whatever plays from the place already is cut by the
    // command this makes room for.
    for (const Command& c : m_commands) {
        // Only a play says whose sound it is.
        if (const auto* play = std::get_if<PlaySound>(&c.action);
            play != nullptr && play->slot == slot) {
            sounds.insert(play->handle);
        }
    }

    drop([&](const Action& a) {
        const auto* put = std::get_if<PutBank>(&a);

        return sounds.contains(sound_of(a)) || (put != nullptr && put->slot == slot);
    });
}

bool WaitingCommands::drop_stream(const StopStream& stop) {
    bool never_seen = false;

    drop([&](const Action& a) {
        const auto* play = std::get_if<PlayStream>(&a);

        // Its start is among what waits.
        if (play != nullptr && play->stream == stop.stream && play->before == 0) {
            never_seen = true;
        }

        return stream_of(a) == stop.stream;
    });

    return never_seen;
}

void WaitingCommands::join_pauses() {
    PauseGroups* last = nullptr;

    // Each run of pauses with no play in between ends up in its first one; the others are emptied,
    // and dropped below.
    for (Command& c : m_commands) {
        // A pause is for the sounds there are, so one before a play and one after differ; and so they do about one
        // that is paused, or goes on, by itself.
        if (std::holds_alternative<PlaySound>(c.action)
            || std::holds_alternative<PlayStream>(c.action) || pauses_one(c.action)) {
            last = nullptr;
            continue;
        }

        auto* pause = std::get_if<PauseGroups>(&c.action);

        if (!pause) {
            continue;
        }

        // The first of a run takes the others in.
        if (last == nullptr) {
            last = pause;
        } else {
            merge(*last, std::exchange(*pause, PauseGroups{}));
        }
    }

    drop([](const Action& a) {
        const auto* pause = std::get_if<PauseGroups>(&a);

        return pause != nullptr && pause->pause == 0 && pause->resume == 0 && pause->stop == 0;
    });
}

}  // namespace openrac::taunter
