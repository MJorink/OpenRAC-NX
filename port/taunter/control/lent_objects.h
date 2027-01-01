// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The big things the mixer thread uses and must not make or free: banks, an effect's state. The game
// thread builds one and lends it; a command brings the pointer; the mixer uses it until another takes
// its place, and then says so with a Retired event. Only then does the game thread free it.
//
// LentObjects::lend gives the pointer for the command, ObjectSlot::put is the mixer's part, and
// LentObjects::take_back the answer to the Retired event.
//
// The game thread owns every object all along, so that none is lost when the engine goes: not one in
// a slot, in a lane, or in an event nobody read.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace openrac::taunter {

class EventQueue;

// The most objects lent at once. Each needs a slot in the event queue for its way back.
constexpr std::size_t kMostLent = 1024;

// The base of what is lent: something to free without knowing what it is.
class LentObject {
public:
    LentObject() = default;
    virtual ~LentObject() = default;
    LentObject(const LentObject&) = delete;
    LentObject& operator=(const LentObject&) = delete;

    // Tells the object that the mixer is done with it. Returns whether nobody else uses it either: until
    // then it is asked again. The game's thread's.
    [[nodiscard]] virtual bool can_go() noexcept { return true; }
};

// The game thread's list of what the mixer has, and its owner.
//
// Neither copyable nor movable; the game thread's alone. Destroy it only once the mixer thread has
// stopped: it frees everything that is still lent.
class LentObjects {
public:
    LentObjects() = default;
    LentObjects(const LentObjects&) = delete;
    LentObjects& operator=(const LentObjects&) = delete;

    // Takes `object` and returns the pointer to send to the mixer, in one command. Returns null,
    // with `object` freed, when kMostLent are out.
    [[nodiscard]] LentObject* lend(std::unique_ptr<LentObject> object);
    // Frees `object`, which a Retired event brought back; or later, when another thread still uses it.
    void take_back(LentObject* object);
    // Frees those of them that nobody uses any more. Once a tick.
    void free_late();

    // Returns how many objects are out, or not freed yet.
    [[nodiscard]] std::size_t size() const { return m_lent.size(); }

private:
    std::unordered_map<LentObject*, std::unique_ptr<LentObject>> m_lent;  // By their address.
    std::vector<LentObject*> m_late;  // Of m_lent, those that came back and could not go.
};

// The mixer's place for one lent object. The mixer thread's alone.
//
// Whatever else points into the object, a voice at its samples say, must have let go of it before
// put() takes it out: the game thread may free it at once.
class ObjectSlot {
public:
    // Puts `object`, or nothing for null, in the place and gives back what was there, as retired at
    // `frame`. Neither locks, waits, allocates nor frees.
    void put(LentObject* object, std::int64_t frame, EventQueue& events) noexcept;

    // Returns what is in the place, which is empty then; another place gets it, or it is lost.
    [[nodiscard]] LentObject* take() noexcept { return std::exchange(m_object, nullptr); }

    // Returns the object in the place, or null.
    [[nodiscard]] LentObject* object() const noexcept { return m_object; }

private:
    LentObject* m_object = nullptr;  // Owned by LentObjects until its Retired event is read.
};

}  // namespace openrac::taunter
