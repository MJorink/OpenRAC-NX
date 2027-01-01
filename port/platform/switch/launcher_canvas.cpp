// SPDX-License-Identifier: GPL-3.0-or-later
// The Switch launcher's picture, drawn on the CPU into one 1280x720 RGBA buffer: the games or a
// page, the side bar over it, and a bottom bar of button hints. Colours come from the launcher's
// appearance settings (launcher_appearance.h); the layout constants are shared with the input code
// in launcher_ui.h, so what a touch hits is what is drawn.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <map>
#include <sstream>
#include <tuple>
#include <stb_truetype.h>

#include "platform/switch/launcher_ui.h"
#include "polaris/features/ui/logo.h"
#include "platform/switch/version.h"

namespace openrac::platform::launcher_ui {
namespace {
using Color = std::uint32_t;

constexpr Color rgb(unsigned r, unsigned g, unsigned b) {
    return r | g << 8 | b << 16 | 0xff000000u;
}
unsigned red(Color c) { return c & 255; }
unsigned green(Color c) { return (c >> 8) & 255; }
unsigned blue(Color c) { return (c >> 16) & 255; }
// `amount` (0..255) of b over a.
Color mix(Color a, Color b, unsigned amount) {
    const auto m = [amount](unsigned x, unsigned y) { return (x * (255 - amount) + y * amount) / 255; };
    return rgb(m(red(a), red(b)), m(green(a), green(b)), m(blue(a), blue(b)));
}
bool light_colour(Color c) { return red(c) * 299 + green(c) * 587 + blue(c) * 114 >= 145000; }

unsigned codepoint(const std::string& s, std::size_t& i) {
    unsigned c = static_cast<unsigned char>(s[i++]);
    if (c < 128) {
        return c;
    }
    int more = (c & 0xe0) == 0xc0 ? 1 : (c & 0xf0) == 0xe0 ? 2 : (c & 0xf8) == 0xf0 ? 3 : 0;
    c &= more == 1 ? 31 : more == 2 ? 15 : 7;
    while (more-- && i < s.size()) {
        unsigned n = static_cast<unsigned char>(s[i++]);
        if ((n & 0xc0) != 0x80) {
            return '?';
        }
        c = (c << 6) | (n & 63);
    }
    return c;
}

struct Hint {
    Key key;
    const char* label;
};
}  // namespace

struct Canvas::Impl {
    // ---- Theme (appearance settings → the roles the pages use) ----
    appearance::Settings appearance_settings;
    Color ink = rgb(10, 15, 30), bar = rgb(13, 19, 38), panel = rgb(18, 25, 51), line = rgb(31, 40, 71),
          text_c = rgb(238, 242, 250), muted = rgb(143, 155, 184), accent = rgb(255, 181, 71);
    Color raised = 0, soft_accent = 0, on_accent = 0, nav = 0, ok = 0, ok_bg = 0, warn = 0, warn_bg = 0, sunk = 0;

    void theme() {
        const auto p = appearance_settings.palette();
        ink = p.background; bar = p.sidebar; panel = p.panel; line = p.border;
        text_c = p.text; muted = p.muted; accent = p.accent;
        const bool light = light_colour(panel);
        raised = mix(panel, text_c, light ? 14 : 22);
        sunk = mix(panel, ink, 150);
        soft_accent = mix(panel, accent, 40);
        on_accent = appearance::contrasting(accent);
        nav = mix(muted, text_c, 90);
        ok = light ? rgb(0, 122, 88) : rgb(94, 224, 181);
        ok_bg = mix(panel, ok, light ? 40 : 50);
        warn = light ? rgb(178, 72, 10) : rgb(255, 154, 92);
        warn_bg = mix(panel, warn, light ? 40 : 55);
    }

    // ---- Pixels ----
    std::vector<Color> pixels = std::vector<Color>(kWidth * kHeight);

    void pixel(int x, int y, Color color, unsigned a = 255) {
        if (unsigned(x) >= unsigned(kWidth) || unsigned(y) >= unsigned(kHeight) || a == 0) {
            return;
        }
        auto& old = pixels[std::size_t(y) * kWidth + x];
        old = a >= 255 ? (color | 0xff000000u) : mix(old, color, a);
    }

    // A rectangle with anti-aliased round corners; `a` < 255 blends it.
    void rect(int x, int y, int w, int h, Color color, int radius = 0, unsigned a = 255) {
        if (w <= 0 || h <= 0) {
            return;
        }
        radius = std::max(0, std::min({radius, w / 2, h / 2}));
        for (int row = 0; row < h; ++row) {
            const int yy = y + row;
            if (yy < 0 || yy >= kHeight) {
                continue;
            }
            const bool corner_row = radius && (row < radius || row >= h - radius);
            if (!corner_row) {
                const int left = std::max(0, x), right = std::min(kWidth, x + w);
                if (a >= 255) {
                    std::fill(pixels.begin() + yy * kWidth + left, pixels.begin() + yy * kWidth + right, color | 0xff000000u);
                } else {
                    for (int xx = left; xx < right; ++xx) pixel(xx, yy, color, a);
                }
                continue;
            }
            const double cy = row < radius ? radius - 0.5 : h - radius - 0.5;
            for (int col = 0; col < w; ++col) {
                double cx = col;
                if (col < radius) cx = radius - 0.5;
                else if (col >= w - radius) cx = w - radius - 0.5;
                else { pixel(x + col, yy, color, a); continue; }
                const double d = std::hypot(col + 0.5 - (cx + 0.5), row + 0.5 - (cy + 0.5));
                const double cover = std::clamp(radius - d + 0.5, 0.0, 1.0);
                if (cover > 0) pixel(x + col, yy, color, unsigned(cover * a));
            }
        }
    }

    void card(int x, int y, int w, int h, Color fill, int r = 20, Color border = 0) {
        rect(x, y, w, h, border ? border : line, r);
        rect(x + 1, y + 1, w - 2, h - 2, fill, r - 1);
    }

    // A filled disc, anti-aliased.
    void disc(float cx, float cy, float r, Color color, unsigned a = 255) {
        for (int y = int(cy - r - 1); y <= int(cy + r + 1); ++y) {
            for (int x = int(cx - r - 1); x <= int(cx + r + 1); ++x) {
                const float d = std::hypot(x + 0.5f - cx, y + 0.5f - cy);
                const float cover = std::clamp(r - d + 0.5f, 0.0f, 1.0f);
                if (cover > 0) pixel(x, y, color, unsigned(cover * a));
            }
        }
    }

    void ring(float cx, float cy, float r, float width, Color color) {
        for (int y = int(cy - r - width); y <= int(cy + r + width); ++y) {
            for (int x = int(cx - r - width); x <= int(cx + r + width); ++x) {
                const float d = std::fabs(std::hypot(x + 0.5f - cx, y + 0.5f - cy) - r);
                const float cover = std::clamp(width / 2 - d + 0.5f, 0.0f, 1.0f);
                if (cover > 0) pixel(x, y, color, unsigned(cover * 255));
            }
        }
    }

    // A thick line with round ends, anti-aliased.
    void segment(float ax, float ay, float bx, float by, float width, Color color) {
        const float half = width / 2;
        const int x0 = int(std::min(ax, bx) - half - 1), x1 = int(std::max(ax, bx) + half + 1);
        const int y0 = int(std::min(ay, by) - half - 1), y1 = int(std::max(ay, by) + half + 1);
        const float dx = bx - ax, dy = by - ay, length = dx * dx + dy * dy;
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const float px = x + 0.5f - ax, py = y + 0.5f - ay;
                const float t = length > 0 ? std::clamp((px * dx + py * dy) / length, 0.0f, 1.0f) : 0;
                const float d = std::hypot(px - t * dx, py - t * dy);
                const float cover = std::clamp(half - d + 0.5f, 0.0f, 1.0f);
                if (cover > 0) pixel(x, y, color, unsigned(cover * 255));
            }
        }
    }

    void triangle(float ax, float ay, float bx, float by, float cx, float cy, Color color) {
        auto edge = [](float x, float y, float a, float b, float c, float d) {
            return (x - a) * (d - b) - (y - b) * (c - a);
        };
        const float sign = edge(cx, cy, ax, ay, bx, by) >= 0 ? 1 : -1;
        for (int y = std::max(0, int(std::min({ay, by, cy}))); y < std::min(kHeight, int(std::max({ay, by, cy})) + 1); ++y) {
            for (int x = std::max(0, int(std::min({ax, bx, cx}))); x < std::min(kWidth, int(std::max({ax, bx, cx})) + 1); ++x) {
                // 2x2 samples for soft edges.
                int inside = 0;
                for (float sy : {0.25f, 0.75f}) for (float sx : {0.25f, 0.75f}) {
                    inside += sign * edge(x + sx, y + sy, ax, ay, bx, by) >= 0
                              && sign * edge(x + sx, y + sy, bx, by, cx, cy) >= 0
                              && sign * edge(x + sx, y + sy, cx, cy, ax, ay) >= 0;
                }
                if (inside) pixel(x, y, color, unsigned(inside * 255 / 4));
            }
        }
    }

    void bolt(int x, int y, int size, Color c) {
        triangle(x + size * .56f, y, x + size * .10f, y + size * .58f, x + size * .58f, y + size * .58f, c);
        triangle(x + size * .42f, y + size * .42f, x + size * .90f, y + size * .42f, x + size * .36f, y + size, c);
    }

    void check(int cx, int cy, float s, Color c) {
        segment(cx - s * .55f, cy + s * .02f, cx - s * .15f, cy + s * .42f, s * .24f, c);
        segment(cx - s * .15f, cy + s * .42f, cx + s * .6f, cy - s * .45f, s * .24f, c);
    }

    void chevron(int cx, int cy, int s, bool right, Color c) {
        const float d = right ? 1.f : -1.f;
        segment(cx - d * s * .3f, cy - s * .6f, cx + d * s * .3f, cy, 2.6f, c);
        segment(cx + d * s * .3f, cy, cx - d * s * .3f, cy + s * .6f, 2.6f, c);
    }

    void image(const artwork::Image& art, int x, int y, int w, int h, bool crop = true, int radius = 0) {
        if (art.width < 1 || art.height < 1 || art.pixels.size() != std::size_t(art.width) * art.height) return;
        const double scale = crop ? std::max(double(w) / art.width, double(h) / art.height)
                                  : std::min(double(w) / art.width, double(h) / art.height);
        const double ox = (art.width - w / scale) / 2, oy = (art.height - h / scale) / 2;
        for (int dy = 0; dy < h; ++dy) for (int dx = 0; dx < w; ++dx) {
            unsigned cover = 255;
            if (radius) {
                const int cx = std::clamp(dx, radius, w - radius - 1), cy = std::clamp(dy, radius, h - radius - 1);
                const double d = std::hypot(dx - cx, dy - cy);
                if (d > radius + 0.5) continue;
                cover = unsigned(std::clamp(radius - d + 0.5, 0.0, 1.0) * 255);
            }
            const int sx = int(ox + dx / scale), sy = int(oy + dy / scale);
            if (sx < 0 || sy < 0 || sx >= art.width || sy >= art.height) continue;
            const auto color = art.pixels[std::size_t(sy) * art.width + sx];
            pixel(x + dx, y + dy, color, (color >> 24) * cover / 255);
        }
    }

    // ---- Text: the system interface font, and an optional display face for titles ----
    struct Face {
        std::vector<std::uint8_t> data;
        stbtt_fontinfo info{};
        bool ok = false;
    };
    Face body, display;
    struct Glyph {
        int w, h, x, y, advance;
        std::vector<unsigned char> alpha;
    };
    std::map<std::tuple<bool, unsigned, int>, Glyph> glyphs;

    Face& face(bool title) { return title && display.ok ? display : body; }

    Glyph& glyph(bool title, unsigned cp, int size) {
        Face& f = face(title);
        // A codepoint the display face lacks comes from the interface font.
        const bool use_display = &f == &display && stbtt_FindGlyphIndex(&display.info, int(cp)) != 0;
        Face& from = use_display ? display : body;
        const auto key = std::tuple(use_display, cp, size);
        if (auto it = glyphs.find(key); it != glyphs.end()) {
            return it->second;
        }
        Glyph g{};
        const float scale = stbtt_ScaleForPixelHeight(&from.info, float(size));
        int advance, bearing;
        stbtt_GetCodepointHMetrics(&from.info, int(cp), &advance, &bearing);
        g.advance = int(std::round(advance * scale));
        if (unsigned char* bitmap = stbtt_GetCodepointBitmap(&from.info, scale, scale, int(cp), &g.w, &g.h, &g.x, &g.y)) {
            g.alpha.assign(bitmap, bitmap + g.w * g.h);
            stbtt_FreeBitmap(bitmap, nullptr);
        }
        return glyphs.emplace(key, std::move(g)).first->second;
    }

    int width(const std::string& s, int size, bool title = false, int tracking = 0) {
        if (!body.ok) return 0;
        int w = 0;
        for (std::size_t i = 0; i < s.size();) w += glyph(title, codepoint(s, i), size).advance + tracking;
        return w;
    }

    // Text with its top at y; cut with an ellipsis past max_width.
    void text(int x, int y, const std::string& s, int size = 20, Color color = 0, int max_width = 10000,
              bool title = false, int tracking = 0) {
        if (!body.ok) return;
        if (!color) color = text_c;
        std::string shown = s;
        if (width(shown, size, title, tracking) > max_width) {
            const std::string dots = "...";
            while (!shown.empty() && width(shown + dots, size, title, tracking) > max_width) {
                shown.pop_back();
                while (!shown.empty() && (static_cast<unsigned char>(shown.back()) & 0xc0) == 0x80) shown.pop_back();
                if (!shown.empty() && (static_cast<unsigned char>(shown.back()) & 0xc0) == 0xc0) shown.pop_back();
            }
            shown += dots;
        }
        Face& f = face(title);
        int ascent, descent, gap;
        stbtt_GetFontVMetrics(&f.info, &ascent, &descent, &gap);
        const int baseline = y + int(std::round(ascent * stbtt_ScaleForPixelHeight(&f.info, float(size))));
        for (std::size_t i = 0; i < shown.size();) {
            auto& g = glyph(title, codepoint(shown, i), size);
            for (int yy = 0; yy < g.h; ++yy) {
                for (int xx = 0; xx < g.w; ++xx) {
                    if (const auto alpha = g.alpha[yy * g.w + xx]) pixel(x + g.x + xx, baseline + g.y + yy, color, alpha);
                }
            }
            x += g.advance + tracking;
        }
    }
    // The y that puts the text's capitals (H) centred on cy.
    int mid_top(int cy, int size, bool title = false) {
        if (!body.ok) return cy;
        Face& f = face(title);
        const float scale = stbtt_ScaleForPixelHeight(&f.info, float(size));
        int ascent, descent, gap, x0, y0, x1, y1;
        stbtt_GetFontVMetrics(&f.info, &ascent, &descent, &gap);
        if (!stbtt_GetCodepointBox(&f.info, 'H', &x0, &y0, &x1, &y1)) y1 = int(ascent * 0.7f);
        return int(std::round(cy + y1 * scale / 2 - ascent * scale));
    }
    // Text centred on (cx, cy).
    void text_mid(int cx, int cy, const std::string& s, int size, Color color, bool title = false) {
        text(cx - width(s, size, title) / 2, mid_top(cy, size, title), s, size, color, 10000, title);
    }
    void text_right(int right, int y, const std::string& s, int size, Color color, int max_width = 10000) {
        text(right - std::min(max_width, width(s, size)), y, s, size, color, max_width);
    }
    void text_centre(int cx, int y, const std::string& s, int size, Color color, bool title = false) {
        text(cx - width(s, size, title) / 2, y, s, size, color, 10000, title);
    }
    void label(int x, int y, const std::string& s, Color color, int size = 13) {  // small capitals line
        text(x, y, s, size, color, 10000, false, 2);
    }

    int wrap(int x, int y, const std::string& message, int size, Color color, int max_width, int max_lines = 4,
             int leading = 0) {
        if (!leading) leading = size * 3 / 2;
        std::istringstream input(message);
        std::string word, current;
        int n = 0;
        while (input >> word) {
            if (!current.empty() && width(current + " " + word, size) > max_width) {
                if (n + 1 == max_lines) {
                    text(x, y + n * leading, current + " " + word, size, color, max_width);
                    return n + 1;
                }
                text(x, y + n * leading, current, size, color, max_width);
                current.clear();
                ++n;
            }
            if (!current.empty()) current += ' ';
            current += word;
        }
        if (!current.empty() && n < max_lines) {
            text(x, y + n * leading, current, size, color, max_width);
            ++n;
        }
        return n;
    }

    // ---- Shared pieces ----
    const renderer::ui::logo::Mask upstream_logo = renderer::ui::logo::draw(38, true);

    void upstream(int x, int y) {
        for (int row = 0; row < upstream_logo.height; ++row) {
            for (int col = 0; col < upstream_logo.width; ++col) {
                pixel(x + col, y + row, col < upstream_logo.name_x ? rgb(232, 163, 12) : text_c,
                      upstream_logo.alpha[row * upstream_logo.width + col]);
            }
        }
    }

    // A round face button: A, B, X or Y.
    void face_button(int cx, int cy, int r, const char* letter, Color fill, Color ink_c) {
        disc(cx, cy, r, fill);
        text_mid(cx, cy, letter, r * 5 / 4, ink_c);
    }

    void key(Key k, int x, int cy) {
        switch (k) {
            case Key::A: face_button(x + 13, cy, 13, "A", text_c, ink); return;
            case Key::B: face_button(x + 13, cy, 13, "B", text_c, ink); return;
            case Key::X: face_button(x + 13, cy, 13, "X", text_c, ink); return;
            case Key::Y: face_button(x + 13, cy, 13, "Y", text_c, ink); return;
            case Key::Plus:
                ring(x + 13, cy, 12, 1.6f, muted);
                rect(x + 8, cy - 1, 10, 3, text_c, 1);
                rect(x + 12, cy - 5, 3, 10, text_c, 1);
                return;
            case Key::LR:
                rect(x, cy - 11, 50, 22, mix(bar, muted, 120), 6);
                rect(x + 2, cy - 9, 46, 18, bar, 5);
                text_mid(x + 25, cy, "L   R", 13, nav);
                return;
            case Key::LeftRight:
                rect(x, cy - 11, 46, 22, mix(bar, muted, 120), 6);
                rect(x + 2, cy - 9, 42, 18, bar, 5);
                triangle(x + 10, cy, x + 18, cy - 5, x + 18, cy + 5, nav);
                triangle(x + 36, cy, x + 28, cy - 5, x + 28, cy + 5, nav);
                return;
            case Key::UpDown:
                rect(x, cy - 11, 46, 22, mix(bar, muted, 120), 6);
                rect(x + 2, cy - 9, 42, 18, bar, 5);
                triangle(x + 15, cy - 5, x + 10, cy + 4, x + 20, cy + 4, nav);
                triangle(x + 31, cy + 5, x + 26, cy - 4, x + 36, cy - 4, nav);
                return;
        }
    }
    int key_width(Key k) { return k == Key::LR ? 50 : (k == Key::LeftRight || k == Key::UpDown) ? 46 : 26; }

    // The bottom bar: button hints, or a notice in their place while there is one.
    struct Hit {
        int from, to;
        Key key;
    };
    std::vector<Hit> hits;
    void footer(std::initializer_list<Hint> hints, const char* exit_label = "Exit", const std::string& notice = {}) {
        rect(0, kFooterY, kWidth, kHeight - kFooterY, bar);
        rect(0, kFooterY, kWidth, 1, line);
        hits.clear();
        const int cy = kFooterY + 29;
        int x = 40;
        if (!notice.empty()) {
            disc(x + 13, cy, 13, soft_accent);
            rect(x + 12, cy - 7, 3, 9, accent, 1);
            rect(x + 12, cy + 4, 3, 3, accent, 1);
            text(x + 36, mid_top(cy, 17), notice, 17, text_c, 1000);
        } else {
            for (const Hint& h : hints) {
                const int from = x;
                key(h.key, x, cy);
                x += key_width(h.key) + 9;
                text(x, mid_top(cy, 16), h.label, 16, nav);
                x += width(h.label, 16);
                hits.push_back({from - 10, x + 10, h.key});
                x += 28;
            }
        }
        if (exit_label) {
            const int w = width(exit_label, 16);
            key(Key::Plus, kWidth - 40 - w - 35, cy);
            text(kWidth - 40 - w, mid_top(cy, 16), exit_label, 16, nav);
            hits.push_back({kWidth - 40 - w - 45, kWidth, Key::Plus});
        }
    }

    // ---- Page icons ----
    void page_icon(Page page, int cx, int cy, Color c, Color hole) {
        switch (page) {
            case Page::Display:
                rect(cx - 10, cy - 8, 20, 14, c, 3); rect(cx - 8, cy - 6, 16, 10, hole, 2);
                rect(cx - 4, cy + 9, 8, 2, c, 1);
                break;
            case Page::Audio:  // speaker
                rect(cx - 9, cy - 4, 5, 8, c, 1);
                triangle(cx - 5, cy - 4, cx + 2, cy - 9, cx + 2, cy + 9, c);
                triangle(cx - 5, cy - 4, cx + 2, cy + 9, cx - 5, cy + 4, c);
                segment(cx + 6, cy - 4, cx + 8, cy, 2, c); segment(cx + 8, cy, cx + 6, cy + 4, 2, c);
                break;
            case Page::Gameplay:  // a clock face
                ring(cx, cy, 9, 2, c); segment(cx, cy - 5, cx, cy, 2, c); segment(cx, cy, cx + 4, cy + 3, 2, c);
                break;
            case Page::Controller:
                rect(cx - 11, cy - 6, 22, 13, c, 6); rect(cx - 9, cy - 4, 18, 9, hole, 4);
                rect(cx - 7, cy - 1, 6, 2, c, 1); rect(cx - 5, cy - 3, 2, 6, c, 1); disc(cx + 5, cy, 1.6f, c);
                break;
            case Page::Game:  // wrench
                ring(cx + 3, cy - 3, 5, 2.4f, c); segment(cx - 8, cy + 8, cx, cy, 3, c);
                break;
            case Page::Artwork:  // picture
                rect(cx - 10, cy - 8, 20, 16, c, 3); rect(cx - 8, cy - 6, 16, 12, hole, 2);
                triangle(cx - 7, cy + 5, cx - 2, cy - 2, cx + 3, cy + 5, c); disc(cx + 4, cy - 2, 2, c);
                break;
            case Page::Appearance:  // palette
                ring(cx, cy, 9, 2, c); disc(cx - 3, cy - 3, 1.8f, c); disc(cx + 3, cy - 3, 1.8f, c); disc(cx + 4, cy + 3, 1.8f, c);
                break;
            case Page::Saves:  // memory card
                rect(cx - 8, cy - 10, 16, 20, c, 3); rect(cx - 6, cy - 8, 12, 16, hole, 2);
                rect(cx - 4, cy - 6, 8, 6, c, 1);
                break;
            default:  // About
                ring(cx, cy, 9, 2, c); rect(cx - 1, cy - 1, 2, 6, c, 1); rect(cx - 1, cy - 5, 2, 2, c, 1);
                break;
        }
    }

    void clear() {
        theme();
        std::fill(pixels.begin(), pixels.end(), ink | 0xff000000u);
    }

    void brand() {
        bolt(40, 24, 28, accent);
        text(78, mid_top(38, 21, true), "OpenRAC-NX", 21, text_c, 300, true);
    }

    // ---- Home: the games in a row ----

    // A picture scaled once to a size it is drawn at again and again, each pixel the mean of what
    // it covers: the icons are drawn smaller than they are.
    std::map<std::tuple<const artwork::Image*, int>, artwork::Image> squares;
    const artwork::Image& square(const std::shared_ptr<const artwork::Image>& art, int size) {
        const auto key = std::tuple(art.get(), size);
        if (auto it = squares.find(key); it != squares.end()) return it->second;
        artwork::Image out;
        out.width = out.height = size;
        out.pixels.resize(std::size_t(size) * size);
        const int side = std::min(art->width, art->height);
        const int ox = (art->width - side) / 2, oy = (art->height - side) / 2;
        for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
            const int x0 = x * side / size, x1 = std::max(x0 + 1, (x + 1) * side / size);
            const int y0 = y * side / size, y1 = std::max(y0 + 1, (y + 1) * side / size);
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx, ++n) {
                const Color c = art->pixels[std::size_t(oy + yy) * art->width + ox + xx];
                r += red(c); g += green(c); b += blue(c);
            }
            out.pixels[std::size_t(y) * size + x] = rgb(r / n, g / n, b / n);
        }
        return squares.emplace(key, std::move(out)).first->second;
    }

    void home(const View& v) {
        if (v.background) {
            image(*v.background, 0, 0, kWidth, kHeight);
            rect(0, 0, kWidth, kHeight, ink, 0, unsigned(v.appearance.tint * 255 / 100));
        }
        brand();
        text_right(kWidth - 40, mid_top(38, 14), std::string(switch_build::kLabel) + "  ·  " + switch_build::kBuildLabel, 14, muted);
        const int count = int(v.games.size());
        for (int i = 0; i < count; ++i) {
            const auto& game = v.games[i];
            const bool on = i == v.game, soon = game.status == Status::ComingSoon;
            const Box b = card_box(i, count, v.game);
            const int radius = on ? 30 : 24;
            if (on) rect(b.x - 7, b.y - 7, b.w + 14, b.h + 14, accent, radius + 7);
            if (on) rect(b.x - 3, b.y - 3, b.w + 6, b.h + 6, ink, radius + 3);
            if (game.art) image(square(game.art, b.w), b.x, b.y, b.w, b.h, true, radius);
            else rect(b.x, b.y, b.w, b.h, panel, radius);
            // The others step back; one that cannot be played yet more so.
            const unsigned dim = soon ? (on ? 120 : 185) : on ? 0 : 110;
            if (dim) rect(b.x, b.y, b.w, b.h, ink, radius, dim);
            const int cx = b.x + b.w / 2;
            int y = b.y + b.h + (on ? 24 : 18);
            text_centre(cx, y, game.title, on ? 30 : 20, on ? text_c : nav, true);
            y += on ? 44 : 30;
            const Color state = game.status == Status::Ready ? ok : soon ? muted : warn;
            const int size = on ? 17 : 14, w = width(game.detail, size) + 18;
            disc(cx - w / 2 + 4, y + 10, on ? 5 : 4, state);
            text(cx - w / 2 + 18, mid_top(y + 10, size), game.detail, size, on ? text_c : muted);
        }
        const Status status = v.games.empty() ? Status::ComingSoon : v.games[v.game].status;
        if (status == Status::Ready) {
            footer({{Key::A, "Play"}, {Key::LR, "Choose game"}, {Key::Y, "Menu"}}, "Exit", v.notice);
        } else if (status == Status::Unprepared) {
            footer({{Key::A, "Prepare"}, {Key::LR, "Choose game"}, {Key::Y, "Menu"}}, "Exit", v.notice);
        } else {
            footer({{Key::LR, "Choose game"}, {Key::Y, "Menu"}}, "Exit", v.notice);
        }
    }

    // ---- The side bar, over the page it was opened from ----
    void side_bar(const View& v) {
        rect(kMenuW, 0, kWidth - kMenuW, kFooterY, rgb(0, 0, 0), 0, 150);
        rect(0, 0, kMenuW, kFooterY, bar);
        rect(kMenuW - 1, 0, 1, kFooterY, line);
        brand();
        for (int i = 0; i < int(v.entries.size()); ++i) {
            const auto& entry = v.entries[i];
            const Box b = menu_box(v.entries, i);
            if (entry.section) label(b.x + 14, b.y - 22, entry.section, muted, 12);
            const bool on = i == v.entry;
            if (on) {
                rect(b.x, b.y, b.w, b.h, accent, 12);
                rect(b.x + 2, b.y + 2, b.w - 4, b.h - 4, raised, 10);
            }
            page_icon(entry.page, b.x + 28, b.y + b.h / 2, on ? accent : muted, on ? raised : bar);
            text(b.x + 54, mid_top(b.y + b.h / 2, 18), entry.label, 18, on ? text_c : nav, b.w - 66);
        }
        footer({{Key::A, "Open"}, {Key::UpDown, "Move"}, {Key::B, "Close"}});
    }

    // ---- Pages ----
    void page_title(const View& v) {
        rect(0, 0, kWidth, 76, bar);
        rect(0, 75, kWidth, 1, line);
        page_icon(v.page, 58, 38, accent, bar);
        text(88, mid_top(38, 26, true), v.title, 26, text_c, 700, true);
        text_right(kWidth - 40, mid_top(38, 16), v.scope, 16, muted);
    }

    // A page of rows, and a panel about the selected row.
    void rows(const View& v) {
        card(kRowsX, kRowsY, kRowsW, kRowsH, panel, 20);
        const int n = int(v.rows.size());
        const int first = first_visible_row(v.selected), end = std::min(n, first + kVisibleRows);
        const bool artwork = v.page == Page::Artwork;
        for (int i = first; i < end; ++i) {
            const int ry = kRowY + (i - first) * kRowStep;
            const auto& row = v.rows[i];
            const int mid = ry + kRowH / 2;
            if (row.heading) {
                label(kRowX + 18, ry + 26, row.label, accent, 13);
                continue;
            }
            const bool sel = i == v.selected;
            if (sel) {
                rect(kRowX, ry, kRowW, kRowH, accent, 12);
                rect(kRowX + 2, ry + 2, kRowW - 4, kRowH - 4, raised, 10);
            }
            text(kRowX + 18, mid_top(mid, 18), row.label, 18, sel ? text_c : mix(muted, text_c, 120), 360);
            const auto& value = row.value;
            const int right = kRowX + kRowW - 18;
            if (value == "On" || value == "Off") {
                const bool on = value == "On";
                rect(right - 52, mid - 14, 52, 28, on ? accent : line, 14);
                disc(on ? right - 16 : right - 36, mid, 11, on ? on_accent : muted);
            } else if (sel && row.action) {
                key(Key::A, right - 26, mid);
                text_right(right - 38, mid_top(mid, 17), value, 17, accent, 320);
            } else if (sel) {
                const int vw = std::min(width(value, 17), 320);
                chevron(right - 6, mid, 12, true, accent);
                text(right - 22 - vw, mid_top(mid, 17), value, 17, accent, vw);
                chevron(right - 34 - vw, mid, 12, false, accent);
            } else {
                text_right(right, mid_top(mid, 17), value, 17, text_c, 340);
            }
            // A colour value also shows its colour.
            appearance::Color swatch = 0;
            if (value.size() == 7 && value[0] == '#' && appearance::parse_color(value, swatch)) {
                const int vw = std::min(width(value, 17), 320) + (sel ? 44 : 0);
                disc(right - vw - 18, mid, 9, line);
                disc(right - vw - 18, mid, 8, swatch);
            }
        }
        if (n > kVisibleRows) {
            const int track = kRowsH - 40;
            rect(kRowsX + kRowsW - 9, kRowsY + 20, 4, track, line, 2);
            const int thumb = std::max(40, track * kVisibleRows / n);
            const int top = (track - thumb) * first / std::max(1, n - kVisibleRows);
            rect(kRowsX + kRowsW - 9, kRowsY + 20 + top, 4, thumb, mix(line, text_c, 90), 2);
        }

        // About the selected row.
        card(kHelpX, kRowsY, kHelpW, kRowsH, panel, 20);
        const int hx = kHelpX + 26, hw = kHelpW - 52;
        int hy = kRowsY + 26;
        if (n > 0) {
            const auto& row = v.rows[std::min(v.selected, n - 1)];
            const int lines = wrap(hx, hy, row.label, 26, text_c, hw, 2, 32);
            hy += lines * 32 + 12;
            if (artwork && v.preview) {
                image(*v.preview, hx, hy, hw, 170, v.preview->width != v.preview->height, 12);
                hy += 186;
            }
            wrap(hx, hy, row.help.empty() ? "Left / Right changes it. Settings are saved as you go." : row.help,
                 16, nav, hw, 7);
        }
        if (!v.notice.empty()) {
            std::string lower = v.notice;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            const bool good = lower.find("not") == std::string::npos && lower.find("fail") == std::string::npos
                              && lower.find("error") == std::string::npos;
            const int by = kRowsY + kRowsH - 100;
            rect(hx - 8, by, hw + 16, 80, good ? ok_bg : warn_bg, 12);
            if (good) check(hx + 12, by + 22, 11, ok);
            else { rect(hx + 11, by + 13, 3, 11, warn, 1); rect(hx + 11, by + 27, 3, 3, warn, 1); }
            wrap(hx + 30, by + 12, v.notice, 14, text_c, hw - 34, 3, 19);
        }

        if (v.page == Page::Controller) {
            footer({{Key::LeftRight, "Change"}, {Key::A, "Rebind"}, {Key::X, "Clear"}, {Key::B, "Back"}, {Key::Y, "Menu"}});
        } else if (artwork) {
            footer({{Key::A, "Select"}, {Key::LeftRight, "Browse"}, {Key::LR, "Other game"}, {Key::B, "Back"}, {Key::Y, "Menu"}});
        } else if (v.page == Page::Game) {
            const bool action = v.selected < n && v.rows[v.selected].action;
            footer({action ? Hint{Key::A, "Select"} : Hint{Key::LeftRight, "Change"}, {Key::LR, "Other game"}, {Key::B, "Back"}, {Key::Y, "Menu"}});
        } else if (v.page == Page::Appearance) {
            footer({{Key::A, "Edit"}, {Key::LeftRight, "Change"}, {Key::B, "Back"}, {Key::Y, "Menu"}});
        } else {
            footer({{Key::LeftRight, "Change"}, {Key::UpDown, "Move"}, {Key::B, "Back"}, {Key::Y, "Menu"}});
        }
    }

    void saves(const View& v) {
        int y = kRowsY;
        for (const auto& save : v.saves) {
            card(40, y, 700, 150, panel, 20);
            rect(68, y + 26, 76, 96, mix(panel, text_c, 40), 12);  // a memory card
            rect(70, y + 28, 72, 92, raised, 10);
            rect(80, y + 38, 52, 34, accent, 5);
            rect(80, y + 102, 52, 7, line, 3);
            text(172, y + 24, save.title, 24, text_c, 540, true);
            text(172, y + 58, save.folder, 14, muted, 540);
            if (save.writable) check(180, y + 104, 11, ok);
            else { rect(178, y + 94, 3, 11, warn, 1); rect(178, y + 108, 3, 3, warn, 1); }
            text(198, y + 92, save.writable ? "Storage works" : "Cannot write: check the SD card", 17, save.writable ? ok : warn, 330);
            text_right(712, y + 92, save.files == 1 ? "1 file" : std::to_string(save.files) + " files", 17, text_c);
            y += 166;
        }
        card(760, kRowsY, 480, kRowsH, panel, 22);
        label(794, 130, "SAVING SAFELY", muted, 13);
        const auto tip = [&](int ty, int number, const char* title, const char* body_text) {
            disc(812, ty + 18, 18, soft_accent);
            text_mid(812, ty + 18, std::to_string(number), 17, accent);
            text(846, ty, title, 20, text_c, 370);
            wrap(846, ty + 30, body_text, 15, nav, 370, 2, 21);
        };
        tip(170, 1, "Save from the game's menu", "Use the in-game Save option, as on the PS2.");
        tip(270, 2, "Wait for it to finish", "Don't close the game while the save message is showing.");
        tip(370, 3, "Exit normally", "Hold L + R + Minus, or quit from the game.");
        wrap(794, 490, "Updating OpenRAC-NX or preparing a game again keeps your saves.", 15, muted, 420, 2, 22);
        footer({{Key::X, "Check again"}, {Key::B, "Back"}, {Key::Y, "Menu"}}, "Exit", v.notice);
    }

    void about(const View& v) {
        card(40, kRowsY, 1200, kRowsH, panel, 22);
        bolt(88, 128, 44, accent);
        text(146, 124, std::string("OpenRAC-NX ") + switch_build::kLabel, 36, text_c, 900, true);
        text(148, 174, "Ratchet & Clank on the Nintendo Switch, natively", 19, accent);
        const auto project = [&](int y, const char* address, const char* what) {
            text(88, y, address, 19, text_c, 1000);
            text(88, y + 28, what, 16, nav, 1100);
        };
        project(226, "github.com/MJorink/OpenRAC-NX",
                "This fork: the deko3d renderer's 60 FPS work, Going Commando and this launcher. Report problems here.");
        project(296, "github.com/BIGGZ22/OpenRAC-NX", "The Switch port this fork continues, started by BIGGZ22.");
        project(366, "github.com/OpenRAC/OpenRAC",
                "The native port both are built on, with the Ratchet & Clank decompilation projects.");
        wrap(88, 446, "Thank you to their developers and contributors. An unofficial fan project, independently maintained. "
             "Not affiliated with or endorsed by Sony Interactive Entertainment, Insomniac Games or Nintendo.", 16, muted, 1100, 3, 24);
        label(88, 532, "BASED ON", muted, 12);
        upstream(88, 556);
        footer({{Key::B, "Back"}, {Key::Y, "Menu"}}, "Exit", v.notice);
    }
};

Canvas::Canvas() : p(std::make_unique<Impl>()) {}

Canvas::~Canvas() = default;

bool Canvas::font(std::span<const std::uint8_t> bytes) {
    auto& f = p->body;
    f.data.assign(bytes.begin(), bytes.end());
    p->glyphs.clear();
    f.ok = !f.data.empty() && stbtt_InitFont(&f.info, f.data.data(), stbtt_GetFontOffsetForIndex(f.data.data(), 0));
    return f.ok;
}

bool Canvas::heading_font(std::span<const std::uint8_t> bytes) {
    auto& f = p->display;
    f.data.assign(bytes.begin(), bytes.end());
    p->glyphs.clear();
    f.ok = !f.data.empty() && stbtt_InitFont(&f.info, f.data.data(), stbtt_GetFontOffsetForIndex(f.data.data(), 0));
    return f.ok;
}

const std::vector<std::uint32_t>& Canvas::pixels() const {
    return p->pixels;
}

std::optional<Key> Canvas::hint_at(int x, int y) const {
    if (y >= kFooterY) {
        for (const auto& hit : p->hits) {
            if (x >= hit.from && x < hit.to) return hit.key;
        }
    }
    return std::nullopt;
}

void Canvas::menu(const View& v) {
    p->appearance_settings = v.appearance;
    p->clear();
    if (v.page == Page::Home) {
        p->home(v);
    } else {
        p->page_title(v);
        if (v.page == Page::Saves) p->saves(v);
        else if (v.page == Page::About) p->about(v);
        else p->rows(v);
    }
    if (v.menu) p->side_bar(v);
}

void Canvas::progress(const std::string& game, const std::string& stage, unsigned done, unsigned total) {
    p->clear();
    p->brand();
    const int x = 210, y = 150, w = 860, h = 400;
    p->card(x, y, w, h, p->panel, 26);
    p->disc(x + 84, y + 84, 28, p->soft_accent);
    p->bolt(x + 70, y + 68, 30, p->accent);
    p->text(x + 130, y + 50, "Preparing " + game, 18, p->accent, w - 180);
    p->wrap(x + 128, y + 78, stage, 30, p->text_c, w - 180, 2, 36);
    const float fraction = total ? std::clamp(float(done) / float(total), 0.0f, 1.0f) : 0;
    p->rect(x + 56, y + 184, w - 112, 16, p->line, 8);
    if (fraction > 0) p->rect(x + 56, y + 184, std::max(16, int((w - 112) * fraction)), 16, p->accent, 8);
    if (total) {
        p->text(x + 56, y + 214, std::to_string(done) + " of " + std::to_string(total), 18, p->text_c);
        p->text_right(x + w - 56, y + 214, std::to_string(int(fraction * 100)) + "%", 18, p->accent);
    } else {
        p->text(x + 56, y + 214, "Working...", 18, p->text_c);
    }
    const int cw = (w - 112 - 14) / 2;
    p->card(x + 56, y + 268, cw, 92, p->sunk, 16);
    p->wrap(x + 76, y + 290, "Keep the console powered. Docked or plugged in is best.", 15, p->nav, cw - 40, 2, 21);
    p->card(x + 70 + cw, y + 268, cw, 92, p->sunk, 16);
    p->check(x + 92 + cw, y + 300, 11, p->ok);
    p->wrap(x + 112 + cw, y + 290, "Your ISO stays in place. Finished scenes are kept if you stop.", 15, p->nav, cw - 76, 2, 21);
    p->footer({}, "Stop and go back");
}

void Canvas::binding(const std::string& action, const std::string& prompt) {
    p->clear();
    p->brand();
    const int x = 210, y = 150, w = 860, h = 400;
    p->card(x, y, w, h, p->panel, 26);
    p->label(x + 48, y + 40, "REBIND CONTROLLER BUTTON", p->accent, 13);
    p->text(x + 46, y + 64, action, 34, p->text_c, w - 96, true);
    p->wrap(x + 48, y + 124, prompt, 24, p->text_c, w - 96, 2, 32);
    p->wrap(x + 48, y + 210, "Press + and - together to cancel. This screen times out after 20 seconds. "
            "Occupied buttons swap assignments.", 17, p->nav, w - 96, 3, 25);
    p->rect(kCancel.x, kCancel.y, kCancel.w, kCancel.h, p->line, 16);
    p->rect(kCancel.x + 2, kCancel.y + 2, kCancel.w - 4, kCancel.h - 4, p->raised, 14);
    p->text_mid(kCancel.x + kCancel.w / 2, kCancel.y + kCancel.h / 2, "Cancel", 20, p->text_c);
    p->footer({}, nullptr);
}
}  // namespace openrac::platform::launcher_ui
