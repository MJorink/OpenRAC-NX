// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The commands a full lane has no room for (lanes.h), on the sender's side. A lane fills up when no
// mixer takes from it: there is no device, or the app is in the background. That can last for hours
// while the game goes on, so this keeps what the mixer will have to do, not all that was asked:
//
// - a value set again replaces the one that waits, but a pause of one sound comes last, as it may be against
//   its group's;
// - what cuts sounds drops the commands that wait for them;
// - a bank taken away before the mixer saw it is dropped with its sounds, and a stream stopped before
//   it is dropped with its recordings.
//
// So what waits is bounded by what there is: for each sound the registry has a play, a change, a pause, a stop and
// how loud it is heard here, for each bank's place two commands, for each stream's place its recordings
// (kMostParts) and four more, for each group's volume, each ducker and each register one, a pause of groups between
// two plays or pauses of one, and seven more. A stop is dropped only with the sound or the stream it is for.

#pragma once

#include <cstddef>
#include <deque>
#include <functional>
#include <vector>

#include "taunter/control/commands.h"

namespace openrac::taunter {

// The commands that wait, in the order they act. A value type for one thread.
class WaitingCommands {
public:
    // Adds `command` behind the others, or lets it take the place of what it makes needless.
    void add(const Command& command);

    // Returns whether none waits.
    [[nodiscard]] bool empty() const { return m_commands.empty(); }

    // Returns how many wait.
    [[nodiscard]] std::size_t size() const { return m_commands.size(); }

    // Returns the first one. There must be one.
    [[nodiscard]] const Command& front() const { return m_commands.front(); }

    // Lets the first one go.
    void pop() { m_commands.pop_front(); }

    // Returns the lent objects of commands that were dropped, and forgets them: the mixer never sees
    // them, so they go straight back to LentObjects.
    std::vector<LentObject*> take_dropped();

private:
    // Lets `later` change the value of a waiting command that sets the same thing. Returns false
    // when none does.
    bool replace(const Action& later);
    // Drops the waiting commands `needless` names, their objects kept for take_dropped().
    void drop(const std::function<bool(const Action&)>& needless);
    // Drops the plays of the bank in `slot`, the commands for those sounds, and the bank itself.
    void drop_bank(std::uint32_t slot);
    // Drops what waits for the stream `stop` stops. Returns whether the mixer has never seen it.
    bool drop_stream(const StopStream& stop);
    // Makes one command of the pauses with no play between them.
    void join_pauses();

    std::deque<Command> m_commands;      // What waits, first to act first.
    std::vector<LentObject*> m_dropped;  // Not owned: take_dropped()'s.
};

}  // namespace openrac::taunter
