// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Draws Deadlocked's online screens to pictures without the game: the front end, its canvas and
// rac4's words, options, filters and made-up server are the real ones; the 2D layer under them is a
// small software one, and the fonts, pictures and texts come from pack.py's folder.
//
//     mpui_shots PACK OUT.ppm SCREEN WIDER LANGUAGE [PRESS,PRESS,...]
//
// SCREEN is a name of OPENRAC_RAC4_FRONT_DEMO, WIDER the window's width against 4:3 (1, 1.333,
// 1.778), LANGUAGE the port's number. A press is a number of mpui/front/input.h, given a frame each.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "common/c_boundary.h"
#include "common/env.h"
#include "game/common/glyph_ink.h"
#include "game/rac4-ntsc/host/mp_front.h"
#include "game/rac4-ntsc/host/mp_front_parts.h"
#include "mpui/steel.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/host_env.h"
#include "openrac/mp_front.h"
#include "openrac/social.h"
#include "openrac/ui.h"

namespace {

constexpr int kHigh = 896;
constexpr float kGameWide = 512.0f;
constexpr float kGameHigh = 448.0f;
constexpr std::uint32_t kPackedImages = 0x10000000u;

struct Image {
    int w = 0, h = 0;
    std::vector<std::uint8_t> rgba;  // Alpha 255 is full.
    openrac::glyphs::PageInk ink;    // Measured on the drawing thread.
};

struct Place {
    int page = 0;
    float x = 0, y = 0, w = 0, h = 0, left = 0, right = 0, top = 0;
};

std::vector<Image> g_images;
std::map<std::string, std::uint32_t> g_named;  // Places in g_images.
std::map<std::pair<int, int>, Place> g_glyphs;
std::map<std::array<int, 3>, float> g_kerning;
std::map<std::pair<int, int>, std::string> g_texts;
std::map<std::uint32_t, std::vector<std::uint8_t>> g_kept;
openrac_front_shape g_shapes[OPENRAC_STEEL_SHAPES];
// The demo callback borrows the screen name from main's arguments on the drawing thread.
const char* g_screen = nullptr;
float g_wider = 1.0f;
int g_wide = 0;
std::vector<float> g_picture;  // Red, green and blue, 0 to 1.

// Reads a shape of the frame: its lines become quads one pixel wide, as in host/mp_steel.c.
void read_shape(std::istream& in) {
    int number = 0, lines = 0, points = 0, parts = 0;
    in >> number >> lines >> points >> parts;
    std::vector<float> x(static_cast<std::size_t>(points)), y(x);

    for (std::size_t n = 0; n < x.size(); ++n) {
        in >> x[n] >> y[n];
    }

    openrac_front_shape& out = g_shapes[number];
    out.quads = parts;

    for (int part = 0; part < parts; ++part) {
        float px[4], py[4];

        if (lines != 0) {
            std::size_t a = 0, b = 0;
            in >> a >> b;
            const float dx = x[b] - x[a], dy = y[b] - y[a];
            const float length = std::max(std::hypot(dx, dy), 0.001f);

            for (int k = 0; k < 4; ++k) {
                const float side = (k & 1) != 0 ? -0.5f : 0.5f;
                px[k] = (k < 2 ? x[a] : x[b]) - dy / length * side;
                py[k] = (k < 2 ? y[a] : y[b]) + dx / length * side;
            }
        } else {
            for (int k = 0; k < 4; ++k) {
                std::size_t at = 0;
                in >> at;
                px[k] = x[at];
                py[k] = y[at];
            }
        }
        for (int k = 0; k < 4; ++k) {
            const int corner = 4 * part + k;
            out.x[corner] = px[k] / 512.0f;
            out.y[corner] = py[k] / 416.0f;
            out.quad[part][k] = static_cast<std::uint8_t>(corner);
        }
    }

    out.corners = 4 * parts;
}

void read_pack(const std::string& folder) {
    std::ifstream index(folder + "/index.txt");
    std::string line;

    while (std::getline(index, line)) {
        std::istringstream in(line);
        std::string what;
        in >> what;

        if (what == "image") {
            std::string kind, name, file;
            Image image;
            in >> kind >> name;
            if (kind == "page") {
                std::string page;
                in >> page;
                name += " " + page;
            }
            in >> image.w >> image.h >> file;
            std::ifstream bytes(folder + "/" + file, std::ios::binary);
            image.rgba.resize(static_cast<std::size_t>(image.w * image.h) * 4);
            bytes.read(
                reinterpret_cast<char*>(image.rgba.data()),
                static_cast<std::streamsize>(image.rgba.size())
            );
            g_named[kind + " " + name] = static_cast<std::uint32_t>(g_images.size());
            g_images.push_back(std::move(image));
        } else if (what == "glyph") {
            int font = 0, code = 0;
            Place p;
            in >> font >> code >> p.page >> p.x >> p.y >> p.w >> p.h >> p.left >> p.right >> p.top;
            g_glyphs[{font, code}] = p;
        } else if (what == "kern") {
            int font = 0, code = 0, next = 0;
            float by = 0;
            in >> font >> code >> next >> by;
            g_kerning[{font, code, next}] = by;
        } else if (what == "text") {
            int language = 0, id = 0;
            std::string hex, text;
            in >> language >> id >> hex;
            for (std::size_t n = 0; n + 1 < hex.size(); n += 2) {
                text += static_cast<char>(std::stoi(hex.substr(n, 2), nullptr, 16));
            }
            g_texts[{language, id}] = text;
        } else if (what == "shape") {
            read_shape(in);
        }
    }
}

int named_image(const std::string& name, openrac_game_ui_image* out) {
    const auto found = g_named.find(name);

    if (found == g_named.end()) {
        return 0;
    }

    const Image& image = g_images[found->second];
    *out = {};
    out->pixels = kPackedImages + found->second;
    out->width = static_cast<std::uint16_t>(image.w);
    out->height = static_cast<std::uint16_t>(image.h);
    out->bits = 32;

    return 1;
}

// One texel as four shares, where 1 is what the console calls 0x80.
std::array<float, 4> texel(const openrac_game_ui_image& image, int x, int y) {
    if (image.width == 0) {
        return {1, 1, 1, 1};
    }

    x = std::clamp(x, 0, image.width - 1);
    y = std::clamp(y, 0, image.height - 1);
    const std::size_t at = static_cast<std::size_t>(y * image.width + x);

    if (image.pixels >= kPackedImages) {
        const std::uint8_t* p = &g_images[image.pixels - kPackedImages].rgba[at * 4];
        return {p[0] / 128.0f, p[1] / 128.0f, p[2] / 128.0f, p[3] / 255.0f};
    }

    const std::uint8_t entry = g_kept[image.pixels][at];
    const std::uint8_t* p = &g_kept[image.palette][std::size_t{entry} * 4];

    return {p[0] / 128.0f, p[1] / 128.0f, p[2] / 128.0f, p[3] / 128.0f};
}

struct Corner {
    float x, y, u, v;
    std::array<float, 4> c;
};

void triangle(
    const openrac_game_ui_image& image,
    const Corner& a,
    const Corner& b,
    const Corner& c,
    bool smooth
) {
    const float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);

    if (std::abs(area) < 1e-6f) {
        return;
    }

    const int x0 = std::max(0, static_cast<int>(std::floor(std::min({a.x, b.x, c.x}))));
    const int x1 = std::min(g_wide, static_cast<int>(std::ceil(std::max({a.x, b.x, c.x}))) + 1);
    const int y0 = std::max(0, static_cast<int>(std::floor(std::min({a.y, b.y, c.y}))));
    const int y1 = std::min(kHigh, static_cast<int>(std::ceil(std::max({a.y, b.y, c.y}))) + 1);
    // A pixel on an edge two triangles share belongs to one of them.
    const auto edge = [](const Corner& p, const Corner& q, float x, float y, float sign) {
        const float e = ((q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x)) * sign;
        const bool top_left = (q.y - p.y) * sign < 0 || (q.y == p.y && (q.x - p.x) * sign > 0);
        return e > 0 || (e == 0 && top_left);
    };
    const float sign = area > 0 ? 1.0f : -1.0f;

    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;

            if (!edge(a, b, px, py, sign) || !edge(b, c, px, py, sign)
                || !edge(c, a, px, py, sign)) {
                continue;
            }

            const float wb = ((px - a.x) * (c.y - a.y) - (c.x - a.x) * (py - a.y)) / area;
            const float wc = ((b.x - a.x) * (py - a.y) - (px - a.x) * (b.y - a.y)) / area;
            const float wa = 1.0f - wb - wc;
            const float u = a.u * wa + b.u * wb + c.u * wc - 0.5f;
            const float v = a.v * wa + b.v * wb + c.v * wc - 0.5f;
            std::array<float, 4> t{};

            if (smooth) {
                const int iu = static_cast<int>(std::floor(u));
                const int iv = static_cast<int>(std::floor(v));
                const float fu = u - static_cast<float>(iu);
                const float fv = v - static_cast<float>(iv);
                const std::array<std::array<float, 4>, 4> four{
                    texel(image, iu, iv),
                    texel(image, iu + 1, iv),
                    texel(image, iu, iv + 1),
                    texel(image, iu + 1, iv + 1)
                };
                for (std::size_t n = 0; n < 4; ++n) {
                    t[n] = (four[0][n] * (1 - fu) + four[1][n] * fu) * (1 - fv)
                           + (four[2][n] * (1 - fu) + four[3][n] * fu) * fv;
                }
            } else {
                t = texel(image, static_cast<int>(u + 0.5f), static_cast<int>(v + 0.5f));
            }

            const float alpha =
                std::clamp(t[3] * (a.c[3] * wa + b.c[3] * wb + c.c[3] * wc), 0.0f, 1.0f);
            float* out = &g_picture[static_cast<std::size_t>(y * g_wide + x) * 3];

            for (std::size_t n = 0; n < 3; ++n) {
                const float ink = std::min(1.0f, t[n] * (a.c[n] * wa + b.c[n] * wb + c.c[n] * wc));
                out[n] += (ink - out[n]) * alpha;
            }
        }
    }
}

void draw(
    const openrac_game_ui_image& image,
    const float (&x)[4],
    const float (&y)[4],
    const float (&u)[4],
    const float (&v)[4],
    const std::uint32_t (&rgba)[4],
    bool smooth
) {
    std::array<Corner, 4> at{};

    for (std::size_t n = 0; n < 4; ++n) {
        const float left = kGameWide * 0.5f - kGameWide * 0.5f * g_wider;
        at[n] =
            {(x[n] - left) / (kGameWide * g_wider) * static_cast<float>(g_wide),
             y[n] / kGameHigh * kHigh,
             u[n],
             v[n],
             {static_cast<float>(rgba[n] & 255) / 255.0f,
              static_cast<float>(rgba[n] >> 8 & 255) / 255.0f,
              static_cast<float>(rgba[n] >> 16 & 255) / 255.0f,
              static_cast<float>(rgba[n] >> 24) / 128.0f}};
    }

    triangle(image, at[0], at[1], at[2], smooth);
    triangle(image, at[1], at[3], at[2], smooth);
}

int glyph(int font, std::uint32_t code, openrac_front_glyph* out) {
    const unsigned number = rac4_front_glyph(code);
    const auto found = g_glyphs.find({font, static_cast<int>(number)});

    if (number == 0 || found == g_glyphs.end()) {
        return 0;
    }

    const Place& p = found->second;
    *out = {p.page, p.x, p.y, p.w, p.h, p.left, p.top, p.right};

    return 1;
}

float kerning(int font, std::uint32_t code, std::uint32_t next) {
    const auto found = g_kerning.find(
        {font, static_cast<int>(rac4_front_glyph(code)), static_cast<int>(rac4_front_glyph(next))}
    );

    return found == g_kerning.end() ? 0.0f : found->second;
}

int shape(int number, float, openrac_front_shape* out) {
    if (number < 0 || number >= OPENRAC_STEEL_SHAPES || g_shapes[number].quads == 0) {
        return 0;
    }

    *out = g_shapes[number];

    return 1;
}

int page(int font, int number, openrac_game_ui_image* out) {
    return named_image("page " + std::to_string(font) + " " + std::to_string(number), out);
}

int picture(int id, openrac_game_ui_image* out) {
    return named_image("picture " + std::to_string(id), out);
}

openrac_front_host g_host =
    {glyph, kerning, page, picture, shape, nullptr, OPENRAC_FRONT_LOOK_DEADLOCKED, 0.0f, nullptr};

// The menus' own red page behind everything, as the title menu has it.
void draw_background() {
    openrac_game_ui_image image{};

    std::fill(g_picture.begin(), g_picture.end(), 0.0f);
    if (picture(0x7E01, &image) == 0) {
        return;
    }

    const float half = kGameWide * 0.5f * g_wider;
    const float l = kGameWide * 0.5f - half, r = kGameWide * 0.5f + half;
    const float w = image.width, h = image.height;
    draw(
        image,
        {l, r, l, r},
        {0, 0, kGameHigh, kGameHigh},
        {0, w, 0, w},
        {0, 0, h, h},
        {0x80808080u, 0x80808080u, 0x80808080u, 0x80808080u},
        true
    );
}

}  // namespace

// Supplies the software canvas to the C front end through ui.h.
void openrac_ui_screen(float* width, float* height) {
    *width = kGameWide;
    *height = kGameHigh;
}

int openrac_ui_draw_quad(const openrac_ui_quad* q) {
    const openrac_game_ui_image image =
        (q->flags & OPENRAC_UI_FLAT) ? openrac_game_ui_image{} : q->image;
    draw(image, q->x, q->y, q->u, q->v, q->rgba, false);
    return 1;
}

// Measures a packed font page with the software canvas's full-range alpha.
int openrac_frame_glyph_ink(const openrac_game_ui_image* page, const float cell[4], float ink[4]) {
    // Only the pack's pages have decoded RGBA pixels.
    if (!page || page->pixels < kPackedImages || page->pixels - kPackedImages >= g_images.size()) {
        return 0;
    }

    Image& image = g_images[page->pixels - kPackedImages];
    constexpr float kOpaque = 255.0f;

    // Measuring a new glyph can grow the cache. Stop allocation errors at the C boundary.
    return openrac::c_boundary::call("openrac_frame_glyph_ink", 0, [&]() -> int {
        return image.ink.find(image.rgba, image.w, kOpaque, cell, ink);
    });
}

int openrac_ui_draw_glyph(const openrac_ui_glyph* g) {
    draw(
        g->page,
        {g->rect[0], g->rect[2], g->rect[0], g->rect[2]},
        {g->rect[1], g->rect[1], g->rect[3], g->rect[3]},
        {g->cell[0], g->cell[2], g->cell[0], g->cell[2]},
        {g->cell[1], g->cell[1], g->cell[3], g->cell[3]},
        g->rgba,
        true
    );
    return 1;
}

int openrac_ui_draw_rect(
    const openrac_game_ui_image* image,
    const float rect[4],
    const float cell[4],
    const uint32_t rgba[4],
    uint32_t flags
) {
    const bool flat = image == nullptr || (flags & OPENRAC_UI_FLAT);
    const openrac_game_ui_image none{};
    const std::uint32_t tones[4] = {rgba[0], rgba[1], rgba[2], rgba[3]};
    draw(
        flat ? none : *image,
        {rect[0], rect[2], rect[0], rect[2]},
        {rect[1], rect[1], rect[3], rect[3]},
        {cell[0], cell[2], cell[0], cell[2]},
        {cell[1], cell[1], cell[3], cell[3]},
        tones,
        true
    );
    return 1;
}

float openrac_game_picture_wider(void) {
    return g_wider;
}

void openrac_game_image_keep(uint32_t at, uint32_t size) {
    const auto* bytes = openrac_guest_base + at;
    g_kept[at].assign(bytes, bytes + size);
}

struct openrac_online_session openrac_online;

uint8_t* openrac_guest_base;
int openrac_game_language;

const char* openrac_game_quick_phrase(int, const char*) {
    return "";
}

const openrac_social_profile* openrac_social_read(void) {
    static const openrac_social_profile profile{};
    return &profile;
}

int openrac_social_invisible(int) {
    return 1;
}

// The options start as the port's do.
int openrac_game_option(const char*, int fallback) {
    return fallback;
}

void openrac_game_set_option(const char*, int) {}

// Returns the screen argument for the demo, the only option this fixture supplies.
const char* openrac_env_string(const char*) {
    return g_screen;
}

void rac4_front_text(char* out, size_t size, int id) {
    const auto found = g_texts.find({std::max(openrac_said_in(), 1), id});
    rac4_front_utf8(
        out,
        size,
        reinterpret_cast<const std::uint8_t*>(found != g_texts.end() ? found->second.c_str() : "")
    );
}

// Draws the selected screen after the requested button presses have settled.
int main(int count, char** values) {
    if (count < 6) {
        std::fprintf(stderr, "mpui_shots PACK OUT.ppm SCREEN WIDER LANGUAGE [PRESSES]\n");
        return 2;
    }

    static std::vector<std::uint8_t> memory(32u << 20);
    openrac_guest_base = memory.data();
    read_pack(values[1]);
    g_screen = values[3];
    g_wider = std::strtof(values[4], nullptr);
    g_wide = static_cast<int>(std::lround(kHigh * 4.0f / 3.0f * g_wider));
    g_picture.resize(static_cast<std::size_t>(g_wide * kHigh) * 3);
    openrac_say_in(std::atoi(values[5]));

    std::vector<std::uint32_t> presses;
    std::istringstream list(count > 6 ? values[6] : "");
    for (std::string each; std::getline(list, each, ',');) {
        presses.push_back(static_cast<std::uint32_t>(std::stoul(each)));
    }

    // A page of a server's own, in its description's words (docs/port/MULTIPLAYER_LOBBY.md).
    static constexpr std::string_view kPage = R"({"schema":3,"revision":1,"screens":[
        {"id":"event","title":"Conquest cup","help":"Every Saturday at 20:00.","on":["online"],"items":[
          {"kind":"text","label":"Starts at eight","look":"heading"},
          {"kind":"choice","key":"map","label":"MAP","choices":["Any","Catacrom Graveyard"],"value":1,
           "action":"server:vote","help":"The next map."},
          {"kind":"toggle","key":"call","label":"CALL ME","action":"server:call"},
          {"kind":"number","key":"bolts","label":"BOLTS","low":0,"high":100,"step":10,"value":50,
           "action":"server:bet"},
          {"kind":"input","key":"team","label":"TEAM","most":12,"action":"server:team"},
          {"kind":"table","columns":[{"label":"WHO","width":60},{"width":40,"align":"right"}],
           "rows":[["Skrunch","12"],["Scorpio","9"]],"action":"server:who"},
          {"kind":"button","label":"FIND GAME","action":"game:find"}]}]})";

    // Up Your Arsenal's look with these fonts: a change of the shared pages must leave it alone.
    if (const auto look = openrac::env::system_variable("MPUI_SHOTS_LOOK")) {
        g_host.look = std::atoi(look->c_str());
        g_host.shape = nullptr;
        g_host.wide = 1.35f;
    }

    openrac_front_install(&g_host);
    if (std::string_view(values[3]) == "page") {
        openrac_front_describe(kPage.data(), kPage.size());
    }
    openrac_front_program_changed();
    static openrac_front_state state;
    // Long enough for a screen to open and every movement to end, before and after the presses.
    const std::size_t settle = 90;
    const std::size_t frames = 2 * settle + presses.size() * 12;

    for (std::size_t n = 0; n < frames; ++n) {
        if (rac4_front_demo(&state) == 0) {
            return 1;
        }

        if (g_host.look == OPENRAC_FRONT_LOOK_UP_YOUR_ARSENAL) {
            state.map_plan = 0;
        }

        openrac_front_input input{};
        input.seconds = 1.0f / 60.0f;
        input.device = count > 7 && std::string_view(values[7]) == "touch"
                           ? OPENRAC_FRONT_DEVICE_TOUCH
                           : OPENRAC_FRONT_DEVICE_PLAYSTATION;
        input.has_pointer = 0;
        if (n >= settle && (n - settle) % 12 == 0 && (n - settle) / 12 < presses.size()) {
            input.presses = presses[(n - settle) / 12];
        }
        if (n + 1 == frames) {
            draw_background();
        }

        openrac_front_frame(&state, &input);
        for (openrac_front_command command; openrac_front_take(&command) != 0;) {
            rac4_front_demo_command(&command);
        }
    }

    std::ofstream out(values[2], std::ios::binary);
    out << "P6\n" << g_wide << " " << kHigh << "\n255\n";
    for (const float share : g_picture) {
        out.put(
            static_cast<char>(
                static_cast<unsigned char>(std::clamp(share, 0.0f, 1.0f) * 255.0f + 0.5f)
            )
        );
    }

    return out.good() ? 0 : 1;
}
