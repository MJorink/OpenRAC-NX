// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What comes out the same picture after picture, kept while it is asked for. Most of Size Matters'
// meshes stand in the same light for as long as they are seen, and a level for two players draws
// each one twice a picture.

#pragma once

#include <cstdint>
#include <unordered_map>
#include <utility>

namespace openrac::game::rac5 {

// Values by a number for all that they are made from. The game draws from one thread, which alone
// uses it.
template <typename Value>
class Repeats {
public:
    // Returns the value for `key`, valid until the next call of get or end_picture. `make` is called
    // with a value to fill, whatever is in it, when there is none yet. A value is kept from the
    // second time on: what moves has another key in every picture, and is asked for once.
    template <typename Make>
    const Value& get(std::uint64_t key, Make&& make) {
        const auto [entry, is_new] = m_entries.try_emplace(key);
        Entry& found = entry->second;

        found.asked = m_picture;

        if (is_new) {
            std::forward<Make>(make)(m_once);
            return m_once;
        }

        if (!found.made) {
            std::forward<Make>(make)(found.value);
            found.made = true;
        }

        return found.value;
    }

    // Ends a picture: forgets, once in a while, what was not asked for in the last ones.
    void end_picture() {
        // Often enough that what moves does not fill the memory.
        constexpr std::uint32_t kPictures = 16;

        if (++m_picture % kPictures == 0) {
            std::erase_if(m_entries, [this](const auto& entry) {
                return m_picture - entry.second.asked > kPictures;
            });
        }
    }

    // Forgets everything.
    void clear() { m_entries.clear(); }

private:
    // One value, and when it was asked for last.
    struct Entry {
        Value value{};
        bool made = false;
        std::uint32_t asked = 0;
    };

    std::unordered_map<std::uint64_t, Entry> m_entries;
    Value m_once{};  // The value of a key that is new.
    std::uint32_t m_picture = 0;
};

}  // namespace openrac::game::rac5
