// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "mpui/front/painter.h"

#include <cmath>
#include <cstddef>

#include "mpui/front/theme.h"

namespace openrac::mpui::front {
namespace {

// The most points an outline is drawn from: a cut panel has eight, a dot sixteen.
constexpr std::size_t kMostPoints = 32;

// Returns the bytes of the UTF-8 character at `at`, one for a byte that starts none.
std::size_t character_bytes(std::string_view text, std::size_t at) {
    const auto lead = static_cast<unsigned char>(text[at]);
    std::size_t bytes = 1;

    // The lead byte's high bits count the bytes.
    if (lead >= 0xF0) {
        bytes = 4;
    } else if (lead >= 0xE0) {
        bytes = 3;
    } else if (lead >= 0xC0) {
        bytes = 2;
    }

    return std::min(bytes, text.size() - at);
}

// Returns the longest start of `text` that prints within `width`, in whole characters.
std::size_t fitting(const Canvas& canvas, std::string_view text, TextStyle style, float width) {
    std::size_t end = 0;

    // Each character is taken while the text up to it still fits.
    while (end < text.size()) {
        const std::size_t next = end + character_bytes(text, end);

        if (canvas.text_width(text.substr(0, next), style) > width) {
            break;
        }

        end = next;
    }

    return end;
}

// Returns the unit vector across the line from `a` to `b`, to its left.
Point across(Point a, Point b) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float length = std::sqrt(dx * dx + dy * dy);

    // Two points in one place have no direction.
    if (length < 1e-4f) {
        return {0.0f, 0.0f};
    }

    return {dy / length, -dx / length};
}

// Returns the offset of a corner between two edges so both keep their width (a mitre), held to
// three widths where the corner is sharp.
Point mitre(Point before, Point after) {
    Point m{(before.x + after.x) * 0.5f, (before.y + after.y) * 0.5f};
    const float d = m.x * m.x + m.y * m.y;

    // Edges that fold back on themselves have no mitre.
    if (d > 1e-4f) {
        const float scale = std::min(1.0f / d, 3.0f);
        m.x *= scale;
        m.y *= scale;
    }

    return m;
}

}  // namespace

void Painter::push(float alpha, float dx, float dy) {
    m_layers.push_back(m_layer);
    m_layer.alpha *= alpha;
    m_layer.dx += dx;
    m_layer.dy += dy;
}

void Painter::pop() {
    // An unmatched pop leaves the picture as it is.
    if (!m_layers.empty()) {
        m_layer = m_layers.back();
        m_layers.pop_back();
    }
}

void Painter::clip(const Area& area) {
    Area placed = area;
    placed.x += m_layer.dx;
    placed.y += m_layer.dy;
    m_clips.push_back(m_clips.empty() ? placed : intersect(placed, m_clips.back()));
    apply_clip();
}

void Painter::unclip() {
    // An unmatched unclip leaves the whole picture open.
    if (!m_clips.empty()) {
        m_clips.pop_back();
    }
    apply_clip();
}

void Painter::apply_clip() {
    m_canvas.clip(m_clips.empty() ? nullptr : &m_clips.back());
}

void Painter::fill(const Area& area, Colour colour) {
    fill_down(area, colour, colour);
}

void Painter::fill_corners(const Area& area, const std::array<Colour, 4>& corners) {
    const Point points[4] =
        {place({area.x, area.y}),
         place({area.right(), area.y}),
         place({area.x, area.bottom()}),
         place({area.right(), area.bottom()})};
    const Colour colours[4] =
        {shade(corners[0]), shade(corners[1]), shade(corners[2]), shade(corners[3])};
    m_canvas.quad(points, colours);
}

void Painter::fill_down(const Area& area, Colour top, Colour bottom) {
    fill_corners(area, {top, top, bottom, bottom});
}

void Painter::fill_across(const Area& area, Colour left, Colour right) {
    fill_corners(area, {left, right, left, right});
}

void Painter::quad(const Point (&corners)[4], const Colour (&colours)[4]) {
    const Point points[4] =
        {place(corners[0]), place(corners[1]), place(corners[2]), place(corners[3])};
    const Colour shaded[4] =
        {shade(colours[0]), shade(colours[1]), shade(colours[2]), shade(colours[3])};
    m_canvas.quad(points, shaded);
}

void Painter::shape(std::span<const Point> points, Colour colour) {
    const Colour shaded = shade(colour);
    const Colour colours[4] = {shaded, shaded, shaded, shaded};

    // A fan of quads from the first point, two triangles of it at a time.
    for (std::size_t n = 1; n + 1 < points.size(); n += 2) {
        const Point last = n + 2 < points.size() ? points[n + 2] : points[n + 1];
        const Point corners[4] =
            {place(points[n]), place(points[n + 1]), place(points[0]), place(last)};
        m_canvas.quad(corners, colours);
    }
}

void Painter::line(std::span<const Point> points, float width, Colour colour, bool closed) {
    const std::size_t count = points.size();

    // A line needs two points, and the outlines here have few.
    if (count < 2 || count > kMostPoints) {
        return;
    }

    const std::size_t edges = closed ? count : count - 1;
    const float feather = m_canvas.pixel();
    const float half = std::max(width * 0.5f - feather * 0.5f, feather * 0.25f);
    const Colour solid = shade(colour);
    const Colour clear = solid.with_alpha(0.0f);
    Point offsets[kMostPoints];

    // Every point's offset is the mitre of the edges that meet there.
    for (std::size_t n = 0; n < count; ++n) {
        const bool has_before = closed || n > 0;
        const bool has_after = closed || n + 1 < count;
        const Point here = points[n];
        const Point after = has_after ? across(here, points[(n + 1) % count]) : Point{};
        const Point before = has_before ? across(points[(n + count - 1) % count], here) : after;
        offsets[n] = mitre(before, has_after ? after : before);
    }

    // Each edge is its solid middle and a soft strip on either side.
    for (std::size_t n = 0; n < edges; ++n) {
        const std::size_t m = (n + 1) % count;
        const Point a = place(points[n]);
        const Point b = place(points[m]);
        const auto at = [&](Point p, Point offset, float distance) {
            return Point{p.x + offset.x * distance, p.y + offset.y * distance};
        };
        const float rails[4] = {-(half + feather), -half, half, half + feather};
        const Colour tones[4] = {clear, solid, solid, clear};

        for (int strip = 0; strip < 3; ++strip) {
            const Point corners[4] =
                {at(a, offsets[n], rails[strip]),
                 at(b, offsets[m], rails[strip]),
                 at(a, offsets[n], rails[strip + 1]),
                 at(b, offsets[m], rails[strip + 1])};
            const Colour colours[4] =
                {tones[strip], tones[strip], tones[strip + 1], tones[strip + 1]};
            m_canvas.quad(corners, colours);
        }
    }
}

void Painter::panel(const Area& area, Colour field, Colour edge, std::uint8_t cut, float size) {
    Point points[8];
    std::size_t count = 0;
    const auto corner = [&](Point whole, Point first, Point second, bool is_cut) {
        // A cut corner is two points, a whole one is one.
        if (is_cut) {
            points[count++] = first;
            points[count++] = second;
        } else {
            points[count++] = whole;
        }
    };
    const float l = area.x, t = area.y, r = area.right(), b = area.bottom();

    corner({l, t}, {l, t + size}, {l + size, t}, (cut & CUT_TOP_LEFT) != 0);
    corner({r, t}, {r - size, t}, {r, t + size}, (cut & CUT_TOP_RIGHT) != 0);
    corner({r, b}, {r, b - size}, {r - size, b}, (cut & CUT_BOTTOM_RIGHT) != 0);
    corner({l, b}, {l + size, b}, {l, b - size}, (cut & CUT_BOTTOM_LEFT) != 0);

    const std::span<const Point> outline(points, count);

    // A see-through field or edge is not drawn at all.
    if (field.a > 0.0f) {
        shape(outline, field);
    }
    if (edge.a > 0.0f) {
        line(outline, theme::kStroke, edge, true);
    }
}

void Painter::outline(const Area& area, Colour colour) {
    constexpr float kEdge = theme::kStroke;
    fill({area.x, area.y, area.w, kEdge}, colour);
    fill({area.x, area.bottom() - kEdge, area.w, kEdge}, colour);
    fill({area.x, area.y + kEdge, kEdge, area.h - 2.0f * kEdge}, colour);
    fill({area.right() - kEdge, area.y + kEdge, kEdge, area.h - 2.0f * kEdge}, colour);
}

void Painter::rule(const Area& row) {
    if (!look().rules) {
        return;
    }

    fill({row.x, row.bottom() - theme::kRule * 0.5f, row.w, theme::kRule}, theme::kLine);
}

void Painter::dot(Point centre, float radius, Colour colour) {
    constexpr int kSides = 16;
    constexpr float kTurn = 6.2831853f;
    Point points[kSides];

    for (int n = 0; n < kSides; ++n) {
        const float angle = kTurn * static_cast<float>(n) / static_cast<float>(kSides);
        points[n] = {centre.x + std::cos(angle) * radius, centre.y + std::sin(angle) * radius};
    }

    shape(points, colour);
    line(points, m_canvas.pixel(), colour, true);
}

std::vector<std::string> Painter::wrap(std::string_view text, TextStyle style, float width) const {
    return wrap_lines(m_canvas, text, as_look(style), width);
}

float second_width(float first, float second, float room) {
    return std::min(second, std::max(room - first, room * 0.5f));
}

TextStyle Painter::as_look(TextStyle style) {
    // The small sizes are those below a row's.
    style.size *= style.size < theme::kBody ? look().small_size : look().text_size;

    return style;
}

float Painter::text(
    const Area& area, std::string_view text, TextStyle style, Colour colour, Align align
) {
    return print(area, text, as_look(style), colour, align);
}

float Painter::text(
    const Area& area, std::string_view text, TextStyle style, Colour colour, const Fit& fit
) {
    style = as_look(style);
    style.across *= fit.across;
    style.size *= fit.size;

    return print_fitted(area, text, style, colour, Align::LEFT);
}

Fit Painter::fit(std::string_view text, TextStyle style, float room) const {
    return fit_of(text, as_look(style), room);
}

Fit Painter::fit_of(std::string_view text, TextStyle style, float room) const {
    // The narrowest a text gets before it prints smaller, and the smallest before it loses its end.
    constexpr float kNarrowest = 0.78f;
    constexpr float kSmallest = 0.8f;
    const float across = style.across;
    Fit out;
    float wide = m_canvas.text_width(text, style);

    // A text a little too wide is printed narrower, as the game's own menus do.
    if (wide > room + 0.5f) {
        out.across = std::max(room / wide, kNarrowest);
        style.across = across * out.across;
        wide = m_canvas.text_width(text, style);
    }

    // Most languages need more room than English: a long word prints smaller rather than cut.
    if (wide > room + 0.5f) {
        out.size = std::max(room / wide, kSmallest);
    }

    return out;
}

float Painter::print(
    const Area& area, std::string_view text, TextStyle style, Colour colour, Align align
) {
    const Fit fit = fit_of(text, style, area.w);
    style.across *= fit.across;
    style.size *= fit.size;

    return print_fitted(area, text, style, colour, align);
}

float Painter::print_fitted(
    const Area& area, std::string_view text, TextStyle style, Colour colour, Align align
) {
    std::string cut;
    float wide = m_canvas.text_width(text, style);

    // Still too wide: as much as fits before "...".
    if (wide > area.w + 0.5f) {
        const float dots = m_canvas.text_width("...", style);
        cut.assign(text.substr(0, fitting(m_canvas, text, style, area.w - dots)));

        while (!cut.empty() && cut.back() == ' ') {
            cut.pop_back();
        }

        cut += "...";
        text = cut;
        wide = m_canvas.text_width(text, style);
    }

    Point at{area.x, area.middle_y() - style.size * 0.5f};

    // Adjacent prompts sit at the row's middle, even when the command had to print smaller.
    if (align == Align::CapsLeft || align == Align::CapsCentre) {
        const Area cap = m_canvas.text_ink("H", style);

        // Keep line centring while the font page is unavailable.
        if (cap.h > 0.0f) {
            at.y = area.middle_y() - cap.middle_y();
        }
    }

    // The horizontal alignment still accounts for the spacing of ordinary text.
    if (align == Align::CENTRE || align == Align::CapsCentre) {
        at.x = area.middle_x() - wide * 0.5f;
    } else if (align == Align::RIGHT) {
        at.x = area.right() - wide;
    }

    shadowed(at, text, style, colour);

    return wide;
}

void Painter::button_text(const Area& area, std::string_view text, TextStyle style, Colour colour) {
    style = as_look(style);
    const Area ink = m_canvas.text_ink(text, style);

    // A font that is still loading has no letters to draw.
    if (ink.w <= 0.0f || ink.h <= 0.0f || area.w <= 0.0f || area.h <= 0.0f) {
        return;
    }

    // Keep the strokes inside the rim even in a font with tall accents or wide capitals.
    const float scale = std::min({1.0f, area.w / ink.w, area.h / ink.h});

    style.size *= scale;
    const Point at{
        area.middle_x() - ink.middle_x() * scale, area.middle_y() - ink.middle_y() * scale
    };
    shadowed(at, text, style, colour);
}

void Painter::shadowed(Point at, std::string_view text, TextStyle style, Colour colour) {
    // The game's text throws its shadow well to the right and a little down.
    const Point under{
        at.x + style.size * look().shadow_across, at.y + style.size * theme::kShadowDown
    };
    m_canvas.text(place(under), text, style, shade(theme::kShadow.faded(colour.a)));
    m_canvas.text(place(at), text, style, shade(colour));
}

float Painter::wrapped(
    const Area& area,
    std::string_view text,
    TextStyle style,
    Colour colour,
    float pitch,
    Align align
) {
    // A text with too many lines prints smaller, by these steps, until all of them fit.
    constexpr std::array kSteps{0.92f, 0.85f, 0.78f};
    style = as_look(style);
    const TextStyle full = style;
    const float apart = pitch;
    std::vector<std::string> lines = wrap_lines(m_canvas, text, style, area.w);

    for (const float step : kSteps) {
        if (static_cast<float>(lines.size()) * pitch <= area.h + 0.5f) {
            break;
        }

        style.size = full.size * step;
        pitch = apart * step;
        lines = wrap_lines(m_canvas, text, style, area.w);
    }

    float used = 0.0f;

    for (const std::string& each : lines) {
        // A line that would leave the area is not printed.
        if (used + pitch > area.h + 0.5f) {
            break;
        }

        print({area.x, area.y + used, area.w, pitch}, each, style, colour, align);
        used += pitch;
    }

    return used;
}

void Painter::icon(Icon icon, const Area& area, float size, Colour colour) {
    Area box{area.middle_x() - size * 0.5f, area.middle_y() - size * 0.5f, size, size};
    box.x += m_layer.dx;
    box.y += m_layer.dy;
    const float drop = std::max(size * 0.07f, 0.8f);
    const Area under{box.x + drop, box.y + drop, box.w, box.h};
    m_canvas.icon(icon, under, shade(theme::kShadow.faded(colour.a * 0.8f)));
    m_canvas.icon(icon, box, shade(colour));
}

void Painter::strip(const Picture& picture, const Area& area, float high, Colour colour) {
    Picture part = picture;
    part.v0 = 0.5f - high * 0.5f;
    part.v1 = 0.5f + high * 0.5f;
    const Point at = place({area.x, area.y});
    m_canvas.picture(part, {at.x, at.y, area.w, area.h}, shade(colour));
}

void Painter::picture(const Picture& picture, const Area& area, Colour colour) {
    Area box = area;
    box.x += m_layer.dx;
    box.y += m_layer.dy;

    // The field stands in for a picture that is still loading.
    if (picture.id == 0 || !m_canvas.picture(picture, box, shade(colour))) {
        fill(area, theme::kField);
    }
}

std::vector<std::string> wrap_lines(
    const Canvas& canvas, std::string_view text, TextStyle style, float width
) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t at = 0;

    while (at < text.size()) {
        const char c = text[at];

        // A line break ends the line where it stands.
        if (c == '\n') {
            lines.push_back(line);
            line.clear();
            ++at;
            continue;
        }

        // A space joins the words on a line and starts none.
        if (c == ' ') {
            ++at;
            continue;
        }

        const std::size_t end = std::min(text.find_first_of(" \n", at), text.size());
        std::string_view word = text.substr(at, end - at);
        at = end;
        const std::string joined =
            line.empty() ? std::string(word) : line + ' ' + std::string(word);

        // The word joins the line while the line fits.
        if (canvas.text_width(joined, style) <= width) {
            line = joined;
            continue;
        }

        if (!line.empty()) {
            lines.push_back(line);
            line.clear();
        }

        // A word wider than the area is broken where it must be.
        while (canvas.text_width(word, style) > width) {
            const std::size_t part =
                std::max(fitting(canvas, word, style, width), character_bytes(word, 0));
            lines.emplace_back(word.substr(0, part));
            word.remove_prefix(part);

            if (word.empty()) {
                break;
            }
        }

        line = word;
    }

    if (!line.empty()) {
        lines.push_back(line);
    }

    return lines;
}

}  // namespace openrac::mpui::front
