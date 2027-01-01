// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The lending that lent_objects.h declares.

#include "taunter/control/lent_objects.h"

#include <utility>

#include "taunter/control/events.h"

namespace openrac::taunter {

LentObject* LentObjects::lend(std::unique_ptr<LentObject> object) {
    // One more might find no room in the event queue on its way back.
    if (m_lent.size() >= kMostLent) {
        return nullptr;
    }

    LentObject* const lent = object.get();

    m_lent.emplace(lent, std::move(object));

    return lent;
}

void LentObjects::take_back(LentObject* object) {
    // Nobody else has it, as most.
    if (object->can_go()) {
        m_lent.erase(object);
    } else {
        m_late.push_back(object);
    }
}

void LentObjects::free_late() {
    std::erase_if(m_late, [this](LentObject* object) {
        const bool free = object->can_go();

        if (free) {
            m_lent.erase(object);
        }

        return free;
    });
}

void ObjectSlot::put(LentObject* object, std::int64_t frame, EventQueue& events) noexcept {
    LentObject* const old = std::exchange(m_object, object);

    // Said after the exchange: from the event on, nothing here can reach it. The same object put in
    // its own place again stays.
    if (old != nullptr && old != object) {
        events.send({.kind = EventKind::Retired, .frame = frame, .object = old});
    }
}

}  // namespace openrac::taunter
