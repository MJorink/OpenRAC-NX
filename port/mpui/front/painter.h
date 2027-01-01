// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Draws the front end's shapes and text on a Canvas: filled areas, soft-edged lines, panels with
// cut corners, shadowed text that is aligned, shortened or wrapped to its area. A screen's opacity
// and its slide while it opens apply to everything drawn between push() and pop().

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "mpui/front/canvas.h"

namespace openrac::mpui::front {

// Horizontal alignment. Beside buttons, centre the capitals vertically within the row.
enum class Align : std::uint8_t {
    LEFT,
    CENTRE,
    RIGHT,
    CapsLeft,
    CapsCentre,
};

// The corners of an area that are cut off.
enum Cut : std::uint8_t {
    CUT_NONE = 0,
    CUT_TOP_LEFT = 1,
    CUT_TOP_RIGHT = 2,
    CUT_BOTTOM_RIGHT = 4,
    CUT_BOTTOM_LEFT = 8,
    CUT_ALL = 15,
};

// How much narrower, then smaller, a text prints to fit its place.
struct Fit {
    float across = 1.0f, size = 1.0f;
};

// Draws on one canvas for one frame.
class Painter {
public:
    explicit Painter(Canvas& canvas) : m_canvas(canvas) {}

    // Returns the picture, in units.
    Area picture() const { return {0.0f, 0.0f, m_canvas.width(), kPictureHeight}; }

    // Draws what follows at `alpha` of its opacity, moved by (`dx`, `dy`), until pop().
    void push(float alpha, float dx, float dy);
    void pop();

    // Cuts what follows to `area` (inside the clip in force), until unclip().
    void clip(const Area& area);
    void unclip();

    // Fills `area`; the second form shades it from the top's colour to the bottom's, the third
    // from the left's to the right's.
    void fill(const Area& area, Colour colour);
    void fill_down(const Area& area, Colour top, Colour bottom);
    void fill_across(const Area& area, Colour left, Colour right);

    // Fills `area` from `lit` in its top right and bottom left corners to `dim` in the other two.
    void fade(const Area& area, Colour lit, Colour dim) {
        fill_corners(area, {dim, lit, lit, dim});
    }

    // Fills the quad `corners` (in strip order), a colour each.
    void quad(const Point (&corners)[4], const Colour (&colours)[4]);

    // Fills the convex outline `points`.
    void shape(std::span<const Point> points, Colour colour);

    // Draws a line `width` units wide through `points`, its slanted edges softened.
    void line(std::span<const Point> points, float width, Colour colour, bool closed);

    // Draws `area` as a panel: its field, its edge, and the corners `cut` cut off by `size`.
    void panel(const Area& area, Colour field, Colour edge, std::uint8_t cut, float size);

    // Draws the edge of `area` inside it: four bars, as the game's panels have.
    void outline(const Area& area, Colour colour);

    // Draws the line under the row `row`.
    void rule(const Area& row);

    // Draws the game's own menu shape `id` in the pose `pose`, each corner where `where` puts it.
    // Returns false while the game has not loaded it.
    bool menu_shape(int id, float pose, Colour colour, const std::function<Point(Point)>& where) {
        return m_canvas.shape(id, pose, shade(colour), [&](Point p) { return place(where(p)); });
    }

    // Draws a filled circle.
    void dot(Point centre, float radius, Colour colour);

    // Returns how wide `text` prints.
    float width(std::string_view text, TextStyle style) const {
        return m_canvas.text_width(text, as_look(style));
    }

    // Splits `text` into the lines that print within `width`, as wrapped() does.
    std::vector<std::string> wrap(std::string_view text, TextStyle style, float width) const;

    // Prints `text` on one line in the middle of `area`'s height: narrower, then smaller to fit its
    // width, and shortened with "..." when that is not enough.
    // Returns the width printed.
    float text(
        const Area& area,
        std::string_view text,
        TextStyle style,
        Colour colour,
        Align align = Align::LEFT
    );
    // Returns how much narrower and smaller text() prints `text` to fit `room`.
    Fit fit(std::string_view text, TextStyle style, float room) const;
    // The same for one of several lines that share a `fit`, so that they stand at one size.
    float text(
        const Area& area, std::string_view text, TextStyle style, Colour colour, const Fit& fit
    );

    // Centres the visible letters of a button label on both axes, shrinking them to fit.
    void button_text(const Area& area, std::string_view text, TextStyle style, Colour colour);

    // Prints `text` on as many lines as it needs, `pitch` apart, from the top of `area`; smaller when
    // they do not all fit, and then as many as do. Returns the height used.
    float wrapped(
        const Area& area,
        std::string_view text,
        TextStyle style,
        Colour colour,
        float pitch,
        Align align = Align::LEFT
    );

    // Draws `icon` in the middle of `area`, `size` units square.
    void icon(Icon icon, const Area& area, float size, Colour colour);

    // Shows the player's skin `skin` in 3D over `area`, in the colour of `team`. Returns false when
    // the game has none to show. `slot` tells several on one screen apart.
    bool hero(int slot, int skin, int team, const Area& area) {
        const Point at = place({area.x, area.y});

        return m_canvas.hero(slot, skin, team, {at.x, at.y, area.w, area.h});
    }

    // Draws `picture` so that it covers `area`, or a quiet field while it is not there.
    void picture(const Picture& picture, const Area& area, Colour colour);

    // Stretches a level strip out of the middle of `picture` over `area`, or draws nothing while the
    // picture is not there. `high` is the strip's share of the picture's height.
    void strip(const Picture& picture, const Area& area, float high, Colour colour);

private:
    // Returns `style` as the game's look prints it.
    static TextStyle as_look(TextStyle style);

    // These take a style that is the look's already. print_fitted() only shortens a line.
    Fit fit_of(std::string_view text, TextStyle style, float room) const;
    float print(
        const Area& area, std::string_view text, TextStyle style, Colour colour, Align align
    );
    float print_fitted(
        const Area& area, std::string_view text, TextStyle style, Colour colour, Align align
    );

    // Draws a line and its shadow from the same foreground origin.
    void shadowed(Point at, std::string_view text, TextStyle style, Colour colour);

    // One push() in force.
    struct Layer {
        float alpha = 1.0f;
        float dx = 0.0f;
        float dy = 0.0f;
    };

    // Returns `p` and `c` with the layers in force applied.
    Point place(Point p) const { return {p.x + m_layer.dx, p.y + m_layer.dy}; }

    Colour shade(Colour c) const { return c.faded(m_layer.alpha); }

    // Fills `area` with a colour at each corner: the top's left and right, then the bottom's.
    void fill_corners(const Area& area, const std::array<Colour, 4>& corners);

    // Hands the canvas the innermost clip.
    void apply_clip();

    Canvas& m_canvas;
    Layer m_layer;
    std::vector<Layer> m_layers;
    std::vector<Area> m_clips;
};

// Returns how much of a line `room` wide its second text gets: `second`, what it wants, unless the
// first, which wants `first`, would keep less than half.
float second_width(float first, float second, float room);

// Splits `text` into the lines that print within `width` units, breaking at spaces and at '\n',
// and inside a word only when the word alone is wider.
std::vector<std::string> wrap_lines(
    const Canvas& canvas, std::string_view text, TextStyle style, float width
);

}  // namespace openrac::mpui::front
