// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The FPS counter's sampling and pixel-font overlay, with asynchronous profiler timings.

#include "polaris/features/ui/fps_counter.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <vector>

#include "common/log.h"
#include "common/stats.h"
#include "polaris/core/frame/colour_transfer.h"
#include "polaris/core/framebuffer.h"
#include "polaris/features/ui/fps_counter_sample.h"

namespace openrac::renderer::ui::fps_counter {

namespace {

// 5 x 7 glyphs, 7 rows of 5 columns each ('#' lit): what the counter's text needs.
struct Glyph {
    char c;
    const char* rows;
};

constexpr Glyph kFont[] = {
    {'0', " ### #   ##  ### # ###  ##   # ### "}, {'1', "  #   ##    #    #    #    #   ### "},
    {'2', " ### #   #    #   #   #   #   #####"}, {'3', "#####   #   #     #     ##   # ### "},
    {'4', "   #   ##  # # #  # #####   #    # "}, {'5', "######    ####     #    ##   # ### "},
    {'6', "  ##  #   #    #### #   ##   # ### "}, {'7', "#####    #   #   #   #    #    #   "},
    {'8', " ### #   ##   # ### #   ##   # ### "}, {'9', " ### #   ##   # ####    #   #  ##  "},
    {'.', "                          ##   ##  "}, {'F', "######    #    #### #    #    #    "},
    {'P', "#### #   ##   ##### #    #    #    "}, {'S', " #####    #     ###     #    ##### "},
    {'M', "#   ### ### # ##   ##   ##   ##   #"}, {'C', " #####    #    #    #    #     ####"},
    {'G', " #####    #    # ####   ##   # ####"}, {'U', "#   ##   ##   ##   ##   ##   # ### "},
    {'-', "               #####               "},
};

const char* glyph(char c) {
    // The font is short, so a straight search finds a character.
    for (const Glyph& g : kFont) {
        // The first glyph for the character wins.
        if (g.c == c) {
            return g.rows;
        }
    }

    return nullptr;
}

constexpr int kCell = 6;    // a glyph and the column after it
constexpr int kMargin = 2;  // around the text, inside its box
constexpr int kRows = 7;

// The graph: a column for each of the last frame times, newest right, from 0 to twice kGraphTick.
constexpr int kGraphWidth = 240;
constexpr int kGraphHeight = 67;  // rows of half a millisecond
constexpr float kGraphTick = 1000.0f / 60.0f;

// Counter samples and the picture of its text, used only by the window thread.
struct State {
    // The previous presentation and the intervals in the current text sample.
    std::chrono::steady_clock::time_point last_shown{};
    FrameSample sample;
    Mode mode = Mode::Off;          // Last sampled display mode.
    std::uint64_t next_serial = 0;  // Next closed profiler frame to consume.
    double gpu_ms = 0;              // Completed GPU pass times.
    int gpu_frames = 0;             // Frames with available GPU measurements.
    std::string text;
    std::string drawn;            // the text the picture holds
    std::uint32_t drawn_ink = 0;  // and its colours
    std::uint32_t drawn_paper = 0;
    int width = 0;  // the text's width in the picture
    // The text's picture. Its width only grows, so a new text rarely makes a new image.
    FrameBuffer picture;
    // The last frame times in milliseconds, a ring written at `times % kGraphWidth`, and their
    // picture, drawn again each frame (Mode::Graph).
    std::array<float, kGraphWidth> ms{};
    std::uint64_t times = 0;
    std::vector<std::uint8_t> graph;
    FrameBuffer graph_picture;
};

// Returns the counter's state; only the window thread uses it.
State& state() {
    static State s;

    return s;
}

// The text's width in pixels, its box included.
int text_width(const std::string& text) {
    return static_cast<int>(text.size()) * kCell - 1 + 2 * kMargin;
}

// Puts `ink` on the lit pixels of glyph `rows` from column `x` of `rgba`, a picture `width`
// pixels wide, below its top margin.
void ink_glyph(
    const char* rows, int x, int width, std::uint32_t ink, std::vector<std::uint8_t>& rgba
) {
    // Each row of the glyph, top to bottom.
    for (int r = 0; r < kRows; ++r) {
        // Each of the glyph's five columns.
        for (int col = 0; col < 5; ++col) {
            // Only the glyph's lit pixels take the ink.
            if (rows[r * 5 + col] == '#') {
                std::memcpy(
                    &rgba[(static_cast<std::size_t>(kMargin + r) * width + x + col) * 4], &ink, 4
                );
            }
        }
    }
}

// The text as a picture `stride` pixels wide (at least the text's width): `ink` glyphs on a
// `paper` box, top row first.
std::vector<std::uint8_t> picture(
    const std::string& text, std::uint32_t ink, std::uint32_t paper, int stride, int height
) {
    const int width = stride;
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(width) * height * 4);

    // Every pixel starts as the paper colour.
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        std::memcpy(&rgba[i], &paper, 4);
    }

    int x = kMargin;

    // Each character takes one cell, left to right.
    for (const char c : text) {
        // A character the font lacks leaves its cell blank.
        if (const char* rows = glyph(c)) {
            ink_glyph(rows, x, width, ink, rgba);
        }

        x += kCell;
    }

    return rgba;
}

// The row (0 on top) a frame time is drawn at.
int graph_row(float ms) {
    const float up = ms / (2.0f * kGraphTick) * static_cast<float>(kGraphHeight - 1);
    return kGraphHeight - 1 - std::clamp(static_cast<int>(up + 0.5f), 0, kGraphHeight - 1);
}

// Draws the frame times as one line, over a line at a tick's 16.7 ms.
void draw_graph(std::uint32_t ink, std::uint32_t paper) {
    State& s = state();

    s.graph.resize(static_cast<std::size_t>(kGraphWidth) * kGraphHeight * 4);
    // The guide: half way from the paper to the ink, channel by channel.
    const std::uint32_t guide = ((ink & 0xFEFEFEFEu) >> 1) + ((paper & 0xFEFEFEFEu) >> 1);
    const int guide_row = graph_row(kGraphTick);
    const auto put = [&s](int x, int y, std::uint32_t colour) {
        std::memcpy(&s.graph[(static_cast<std::size_t>(y) * kGraphWidth + x) * 4], &colour, 4);
    };

    // The empty graph: paper, with the guide across it.
    for (int y = 0; y < kGraphHeight; ++y) {
        for (int x = 0; x < kGraphWidth; ++x) {
            put(x, y, y == guide_row ? guide : paper);
        }
    }

    const int n = static_cast<int>(std::min<std::uint64_t>(s.times, kGraphWidth));
    int last = -1;

    // Each time, oldest first, joined to the one before it.
    for (int i = 0; i < n; ++i) {
        const int row = graph_row(s.ms[(s.times - static_cast<std::uint64_t>(n - i)) % kGraphWidth]);
        const int from = last < 0 ? row : last;

        for (int y = std::min(from, row); y <= std::max(from, row); ++y) {
            put(kGraphWidth - n + i, y, ink);
        }

        last = row;
    }
}

// Consumes completed frames once; pending GPU queries remain asynchronous.
void sample_timings() {
    State& s = state();

    std::size_t back = 0;

    // Find the unread suffix, then consume it in frame order.
    while (const stats::Frame* frame = stats::history(back)) {
        // A frame already read ends the unread run.
        if (frame->serial < s.next_serial) {
            break;
        }

        ++back;
    }

    // The unread frames are taken oldest first.
    while (back > 0) {
        const stats::Frame& frame = *stats::history(--back);

        // An unfinished query is retried next frame without blocking the GPU.
        if (frame.pending_gpu != 0) {
            break;
        }

        s.next_serial = frame.serial + 1;
        const double gpu_ms = frame.gpu_ms();

        // Unsupported timers display a dash rather than inventing a zero GPU cost.
        if (gpu_ms >= 0) {
            s.gpu_ms += gpu_ms;
            ++s.gpu_frames;
        }
    }
}

// Formats each quarter-second sample and starts the next averaging window.
void update_text() {
    State& s = state();

    const double fps = s.sample.fps();

    // FPS and whole-frame milliseconds come from the same displayed intervals.
    if (s.mode != Mode::Timings) {
        s.text = std::format("{:.0f} FPS {:.1f} MS", fps, s.sample.frame_ms());
    } else {
        const std::string gpu =
            s.gpu_frames > 0 ? std::format("{:.1f}", s.gpu_ms / s.gpu_frames) : "--";
        s.text = std::format("{:.0f} FPS CPU {:.1f} MS GPU {} MS", fps, s.sample.cpu_ms(), gpu);
    }

    s.sample = {};
    s.gpu_ms = 0;
    s.gpu_frames = 0;
}

}  // namespace

void frame_drawn(std::chrono::steady_clock::time_point now, double swap_seconds, Mode mode) {
    State& s = state();

    using namespace std::chrono;
    stats::set_enabled(stats::Client::FrameCounter, mode == Mode::Timings);

    // Changing mode starts a fresh sample without destroying the picture.
    if (mode != s.mode) {
        s.mode = mode;
        s.last_shown = now;
        s.sample = {};
        s.gpu_ms = 0;
        s.gpu_frames = 0;
        s.text.clear();
        const stats::Frame* latest = stats::history(0);

        s.next_serial = latest ? latest->serial + 1 : 0;
    }

    // Hidden counters need no samples or profiler history.
    if (mode == Mode::Off) {
        return;
    }

    // Only the timings mode reads the frame stats.
    if (mode == Mode::Timings) {
        sample_timings();
    }

    const double seconds = duration<double>(now - s.last_shown).count();

    s.sample.add(seconds, swap_seconds);
    s.ms[s.times++ % kGraphWidth] = static_cast<float>(seconds * 1000.0);
    s.last_shown = now;

    // Four times a second keeps the text responsive and readable.
    if (s.sample.seconds >= 0.25) {
        update_text();
    }
}

namespace {

// Draws the text into its picture again when it or its colours changed. Returns the text's width
// there; 0 when there is no memory for the picture.
int refresh_picture(std::uint32_t ink, std::uint32_t paper, int h) {
    State& s = state();

    // The picture holds this text already.
    if (s.text == s.drawn && ink == s.drawn_ink && paper == s.drawn_paper) {
        return s.width;
    }

    const int w = text_width(s.text);

    // A picture of a new size is a new image: up to 2 ms on Adreno when the text's length changed.
    if (w > s.picture.width()) {
        std::string error;

        // Without a picture the text is tried again next frame.
        if (!s.picture.create_colour((w + 63) / 64 * 64, h, error)) {
            log::warn("the frame counter cannot be drawn: {}", error);
            s.drawn.clear();
            return 0;
        }
    }

    s.picture.write(picture(s.text, ink, paper, s.picture.width(), h));
    s.drawn = s.text;
    s.drawn_ink = ink;
    s.drawn_paper = paper;
    s.width = w;

    return w;
}

// Draws the graph over `framebuffer`, its top left corner at (x, y) from the bottom left, each of
// its pixels `size` wide.
void show_graph(
    unsigned framebuffer, int x, int y, int size, std::uint32_t ink, std::uint32_t paper
) {
    State& s = state();
    std::string error;

    // Without a picture the graph is left out.
    if (s.graph_picture.width() == 0
        && !s.graph_picture.create_colour(kGraphWidth, kGraphHeight, error)) {
        log::warn("the frame graph cannot be drawn: {}", error);
        return;
    }

    draw_graph(ink, paper);
    s.graph_picture.write(s.graph);
    blit_colour(
        s.graph_picture.id(),
        framebuffer,
        {{0, 0}, {kGraphWidth, kGraphHeight}, {x, y}, {x + kGraphWidth * size, y - kGraphHeight * size}}
    );
}

}  // namespace

// NOLINTNEXTLINE(readability-function-size): public API with six inputs, kept for its callers
void draw(
    unsigned framebuffer,
    int width,
    int height,
    std::uint32_t ink,
    std::uint32_t paper,
    Corner corner
) {
    const State& s = state();

    // No text or no window has nothing to draw.
    if (s.text.empty() || width <= 0 || height <= 0) {
        return;
    }

    const int h = kRows + 2 * kMargin;
    const int w = refresh_picture(ink, paper, h);

    // There is no picture to draw.
    if (w == 0) {
        return;
    }

    // Whole pixels of the picture, two to a 448-line frame's line, so the glyphs stay sharp.
    // Include both four-pixel outer margins when fitting the longer timing line.
    const int scale = std::max(1, std::min((height + 224) / 448 * 2, width / (w + 8)));
    const bool right = corner == Corner::TopRight || corner == Corner::BottomRight;
    const bool bottom = corner == Corner::BottomLeft || corner == Corner::BottomRight;
    const int x0 = right ? width - 4 * scale - w * scale : 4 * scale;
    const int y1 = bottom ? 4 * scale + h * scale : height - 4 * scale;

    // The picture's first row is its top; a target counts rows from the bottom.
    blit_colour(
        s.picture.id(), framebuffer, {{0, 0}, {w, h}, {x0, y1}, {x0 + w * scale, y1 - h * scale}}
    );

    // The graph goes beside the text.
    if (s.mode == Mode::Graph) {
        // Half the text's scale, on the text's side towards the picture's middle.
        const int size = std::max(1, scale / 2);

        show_graph(
            framebuffer,
            right ? width - 4 * scale - kGraphWidth * size : 4 * scale,
            bottom ? y1 + (2 + kGraphHeight) * size : y1 - h * scale - 2 * size,
            size,
            ink,
            paper
        );
    }
}

void release() {
    State& s = state();

    stats::set_enabled(stats::Client::FrameCounter, false);

    s.picture.release();
    s.graph_picture.release();
    s.times = 0;
    s.text.clear();
    s.drawn.clear();
    s.mode = Mode::Off;
    s.sample = {};
}

}  // namespace openrac::renderer::ui::fps_counter
