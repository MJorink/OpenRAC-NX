// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Log lines of the game's thread that another one writes. A line takes the log's lock and goes to a file: the
// game would wait for both, and most of all when the computer is already behind, which is what some of
// them say.

#pragma once

#include <array>
#include <cstddef>
#include <format>
#include <string_view>
#include <utility>

#include "common/log.h"
#include "taunter/control/spsc_queue.h"

namespace openrac::taunter {

// The lines. Neither copyable nor movable. Adding one neither locks, waits, allocates nor frees; more than there
// is room for are left out.
class LaterLog {
public:
    LaterLog() = default;

    // What nobody has written. Every other thread has ended.
    ~LaterLog() { write_all(); }

    LaterLog(const LaterLog&) = delete;
    LaterLog& operator=(const LaterLog&) = delete;

    // ---- The game's thread's ----

    // Adds a line of `level`, cut off after some 240 characters; nothing for a level the log drops.
    template <typename... Args>
    void add(log::Level level, std::format_string<Args...> format, Args&&... args) {
        // Nobody wants to know.
        if (level < log::level()) {
            return;
        }

        Line line;

        line.level = level;
        line.size = static_cast<std::size_t>(
            std::format_to_n(
                line.text.begin(), line.text.size(), format, std::forward<Args>(args)...
            )
                .out
            - line.text.begin()
        );
        (void)m_lines.push(line);
    }

    // ---- Of one thread at a time, which may wait ----

    // Writes the lines there are.
    void write_all() {
        while (const Line* const line = m_lines.front()) {
            log::write(line->level, std::string_view(line->text.data(), line->size));
            m_lines.pop();
        }
    }

    // ---- Any thread ----

    // Returns whether there is a line to write.
    [[nodiscard]] bool waiting() const noexcept { return m_lines.written() != m_lines.read(); }

private:
    // One line.
    struct Line {
        log::Level level = log::Level::Info;
        std::size_t size = 0;          // Its length.
        std::array<char, 240> text{};  // Its characters.
    };

    SpscQueue<Line, 32> m_lines;  // Those that wait.
};

}  // namespace openrac::taunter
