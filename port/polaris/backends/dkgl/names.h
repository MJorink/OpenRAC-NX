// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// GL object names and what they name (dkgl_internal.h). Every draw looks up its buffers, textures,
// program and vertex array, some of them several times: a name is found through a table by name,
// without hashing. The objects stay in the map's nodes, which never move, so a pointer from find()
// holds until the name is erased.
#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace openrac::dkgl::detail {

template <typename T>
class Names {
public:
    using Name = std::uint32_t;
    // Names from here on are found in the map: names only go up, and the table is not to follow a
    // stray one.
    static constexpr Name kTable = 1u << 18;

    Name next = 1;

    Name make() {
        const Name name = next++;
        put(name, T{});
        return name;
    }
    // Names an object; one already there stays as it is.
    void put(Name name, T object) {
        T* const at = &m_objects.emplace(name, std::move(object)).first->second;
        if (name < kTable) {
            if (name >= m_table.size()) {
                m_table.resize(static_cast<std::size_t>(name) + 1);
            }
            m_table[name] = at;
        }
    }
    void erase(Name name) {
        if (name < m_table.size()) {
            m_table[name] = nullptr;
        }
        m_objects.erase(name);
    }
    void clear() {
        m_table.clear();
        m_objects.clear();
    }
    T* find(Name name) {
        if (name < m_table.size()) {
            return m_table[name];
        }
        if (name < kTable) {
            return nullptr;
        }
        const auto it = m_objects.find(name);
        return it == m_objects.end() ? nullptr : &it->second;
    }
    std::unordered_map<Name, T>& objects() { return m_objects; }

private:
    std::unordered_map<Name, T> m_objects;
    std::vector<T*> m_table;  // by name; null: none
};

}  // namespace openrac::dkgl::detail
