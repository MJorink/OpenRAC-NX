// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A game's draw distance exceptions: the moby classes that keep the game's own draw distance at
// every Draw distance setting. Each game lists them in port/game/<game>/draw_distance.tsv.

#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace openrac::host {

// One game's draw_distance.tsv, read. Lines that start with # and empty lines are skipped. Every
// other line is one class, four fields split by tabs: class number, levels, name, reason. A row
// that does not fit is left out and named in errors().
class DrawDistanceList {
public:
    // Reads the list from `tsv`, the text of a draw_distance.tsv.
    explicit DrawDistanceList(std::string_view tsv);

    // Whether the class keeps the game's draw distance.
    [[nodiscard]] bool has(int class_id) const;

    // The listed classes, sorted.
    [[nodiscard]] const std::vector<int>& classes() const { return m_classes; }

    // One line for each row left out, with its line number.
    [[nodiscard]] const std::vector<std::string>& errors() const { return m_errors; }

private:
    // The listed class numbers, sorted, each once.
    std::vector<int> m_classes;
    // One message per row left out.
    std::vector<std::string> m_errors;
};

// One game's draw_distance_places.tsv, read: boxes of a level where the game keeps mobys in store, out
// of sight only by their draw distance. Four fields split by tabs: level, the box's low corner and its
// high corner ("x y z"), how many mobys stand there. A row that does not fit is named in errors().
class DrawDistancePlaces {
public:
    // Reads the places from `tsv`.
    explicit DrawDistancePlaces(std::string_view tsv);

    // Whether `at` lies in one of `level`'s places.
    [[nodiscard]] bool has(int level, const std::array<float, 3>& at) const;

    // How many places there are.
    [[nodiscard]] std::size_t size() const { return m_places.size(); }

    // One line for each row left out, with its line number.
    [[nodiscard]] const std::vector<std::string>& errors() const { return m_errors; }

private:
    struct Place {
        int level = 0;
        std::array<int, 3> low{}, high{};
    };

    std::vector<Place> m_places;
    std::vector<std::string> m_errors;
};

}  // namespace openrac::host
