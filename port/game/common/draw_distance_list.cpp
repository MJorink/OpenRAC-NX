// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The draw distance list's reader: splits the TSV into rows and fields and checks each row.

#include "game/common/draw_distance_list.h"

#include <algorithm>
#include <charconv>
#include <format>

namespace openrac::host {

namespace {

// Returns the pieces of `line` between each `by`, empty pieces kept, so a row's field count shows.
std::vector<std::string_view> split(std::string_view line, char by) {
    std::vector<std::string_view> parts;

    // Ends after the piece with no `by` after it.
    for (;;) {
        const auto at = line.find(by);

        parts.push_back(line.substr(0, at));

        // The last piece has no separator after it.
        if (at == std::string_view::npos) {
            return parts;
        }

        line.remove_prefix(at + 1);
    }
}

// Returns the whole numbers in `text`, split by spaces; none when a part is not one.
std::vector<int> numbers(std::string_view text) {
    std::vector<int> values;

    // Each part must be a number from end to end.
    for (const std::string_view part : split(text, ' ')) {
        int value = 0;
        const auto [end, error] = std::from_chars(part.data(), part.data() + part.size(), value);

        if (error != std::errc{} || end != part.data() + part.size()) {
            return {};
        }

        values.push_back(value);
    }

    return values;
}

}  // namespace

DrawDistanceList::DrawDistanceList(std::string_view tsv) {
    int number = 0;

    // Each line is one row; its number is counted for the error messages.
    for (std::string_view line : split(tsv, '\n')) {
        ++number;

        // A file saved with Windows line ends still reads the same.
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }

        // Blank lines and # comments are not rows.
        if (line.empty() || line.front() == '#') {
            continue;
        }

        const auto fields = split(line, '\t');
        int class_id = 0;

        const auto [end, error] =
            std::from_chars(fields[0].data(), fields[0].data() + fields[0].size(), class_id);

        // A row needs four fields and a whole, non-negative class number in the first.
        if (fields.size() != 4 || error != std::errc{} || end != fields[0].data() + fields[0].size()
            || class_id < 0) {
            m_errors.push_back(std::format("line {}: needs class, levels, name, reason", number));
            continue;
        }

        // Levels, name and reason must each say something.
        if (std::any_of(fields.begin() + 1, fields.end(), [](auto f) { return f.empty(); })) {
            m_errors.push_back(std::format("line {}: an empty field", number));
            continue;
        }

        // Each class may be listed once; a second row for it is reported and left out.
        if (has(class_id)) {
            m_errors.push_back(std::format("line {}: class {} is listed twice", number, class_id));
            continue;
        }

        // Inserted in order so has() can binary search.
        m_classes.insert(std::upper_bound(m_classes.begin(), m_classes.end(), class_id), class_id);
    }
}

bool DrawDistanceList::has(int class_id) const {
    return std::binary_search(m_classes.begin(), m_classes.end(), class_id);
}

DrawDistancePlaces::DrawDistancePlaces(std::string_view tsv) {
    int number = 0;

    // Each line is one row, as a DrawDistanceList's.
    for (std::string_view line : split(tsv, '\n')) {
        ++number;

        // A file saved with Windows line ends still reads the same.
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }

        // Blank lines and # comments are not rows.
        if (line.empty() || line.front() == '#') {
            continue;
        }

        const auto fields = split(line, '\t');
        const auto low = fields.size() == 4 ? numbers(fields[1]) : std::vector<int>{};
        const auto high = fields.size() == 4 ? numbers(fields[2]) : std::vector<int>{};
        const auto level = numbers(fields[0]);

        // A level, and two corners of three whole numbers.
        if (level.size() != 1 || low.size() != 3 || high.size() != 3) {
            m_errors.push_back(std::format("line {}: needs level, low, high, mobys", number));
            continue;
        }

        m_places.push_back({level[0], {low[0], low[1], low[2]}, {high[0], high[1], high[2]}});
    }
}

bool DrawDistancePlaces::has(int level, const std::array<float, 3>& at) const {
    return std::ranges::any_of(m_places, [&](const Place& p) {
        const auto inside = [&](std::size_t k) {
            return at[k] >= static_cast<float>(p.low[k]) && at[k] <= static_cast<float>(p.high[k]);
        };

        return p.level == level && inside(0) && inside(1) && inside(2);
    });
}

}  // namespace openrac::host
