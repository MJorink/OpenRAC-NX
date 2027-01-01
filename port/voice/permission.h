// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Who may use the microphone: one game of a player's at a time, and only when the system allows it.

#pragma once

namespace openrac::voice {

// The right to the microphone among this user's games: a second one may listen, and cannot capture. Held for as
// long as the object lives. Neither copyable nor movable.
class CaptureLease {
public:
    CaptureLease();
    ~CaptureLease();
    CaptureLease(const CaptureLease&) = delete;
    CaptureLease& operator=(const CaptureLease&) = delete;

    // Returns whether this game has it.
    [[nodiscard]] bool owned() const { return m_owned; }

private:
    bool m_owned = false;  // owned()'s.
#ifdef _WIN32
    void* m_lock = nullptr;  // A named mutex.
#elif !defined(__ANDROID__)
    int m_lock = -1;  // A locked file.
#endif
};

// What the system says about the microphone.
enum class Permission {
    Pending,  // Nobody has answered yet.
    Allowed,  // It may be opened.
    Denied,   // It may not.
    Paused    // Not now: the app is in the background.
};

// Returns what it says now. With `request` the player is asked, once, when nobody has answered.
Permission microphone_permission(bool request);

}  // namespace openrac::voice
