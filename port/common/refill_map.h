// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A std::unordered_map filled anew every tick without an allocation per entry: its nodes are taken
// out and put back under the new keys. The C library of the Switch has one lock for every
// allocation, which the game's thread and the render worker then wait for each other on.

#pragma once

#include <utility>
#include <vector>

namespace openrac {

template<class Map>
class RefillMap {
  public:
    // Empties `map`, keeping its nodes for put().
    void clear(Map& map) {
        m_spare.reserve(m_spare.size() + map.size());
        while (!map.empty()) {
            m_spare.push_back(map.extract(map.begin()));
        }
    }

    // map[key] = value, with a kept node when there is one.
    void put(Map& map, const typename Map::key_type& key, const typename Map::mapped_type& value) {
        if (m_spare.empty()) {
            map[key] = value;
            return;
        }
        typename Map::node_type node = std::move(m_spare.back());
        m_spare.pop_back();
        node.key() = key;
        node.mapped() = value;
        auto put = map.insert(std::move(node));
        if (!put.inserted) {
            put.position->second = value;
            m_spare.push_back(std::move(put.node));
        }
    }

  private:
    std::vector<typename Map::node_type> m_spare;
};

}  // namespace openrac
