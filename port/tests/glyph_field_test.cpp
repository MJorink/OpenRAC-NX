// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A glyph page's distance field (renderer/textures/glyph_field.h) against the plain way to make it,
// kept here: every byte the same, for pages of glyph-like shapes, noise, and sides of a few texels.
// With an argument it also prints how long each way takes for a 256 x 128 page.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <random>
#include <thread>
#include <vector>

#include "check.h"
#include "common/parallel.h"
#include "common/ps2_lanes.h"
#include "renderer/textures/glyph_field.h"

using openrac::renderer::Rgba8Image;

namespace {

void in_bands(int n, const std::function<void(int, int)>& body) { body(0, n); }

// The squared distance of every texel to the nearest texel where `inside` is set, exact up to
// `reach` texels; a farther one is (reach + 1)^2, only known to be farther. The field needs no more
// (its value is clamped there), and bounding it costs a few operations a texel where the full
// transform (Felzenszwalb and Huttenlocher) took about 20 ms for a 1024 x 512 field. A texel's
// distance is the least dx^2 + dy^2 over the set texels, so the columns' nearest dy^2 first, then
// the least dx^2 + column within reach along each row: whole numbers, the same as the full one.
std::vector<float> distance_2d(const std::vector<std::uint8_t>& inside, int w, int h, int reach) {
    const int far = reach + 1;
    std::vector<int> column(static_cast<std::size_t>(w * h));
    // Columns, a band of them on each thread: down, then up.
    in_bands(w, [&](int x0, int x1) {
        std::vector<int> run(static_cast<std::size_t>(x1 - x0), far);
        for (int y = 0; y < h; ++y) {
            for (int x = x0; x < x1; ++x) {
                const std::size_t i = static_cast<std::size_t>(y * w + x);
                int& r = run[static_cast<std::size_t>(x - x0)];
                r = inside[i] ? 0 : std::min(r + 1, far);
                column[i] = r;
            }
        }
        std::fill(run.begin(), run.end(), far);
        for (int y = h - 1; y >= 0; --y) {
            for (int x = x0; x < x1; ++x) {
                const std::size_t i = static_cast<std::size_t>(y * w + x);
                int& r = run[static_cast<std::size_t>(x - x0)];
                r = inside[i] ? 0 : std::min(r + 1, far);
                const int dy = std::min(column[i], r);
                column[i] = dy * dy;
            }
        }
    });
    // Rows, a band of them on each thread.
    std::vector<float> grid(static_cast<std::size_t>(w * h));
    in_bands(h, [&](int y0, int y1) {
        std::vector<int> gap(static_cast<std::size_t>(w));  // to the nearest column within reach
        for (int y = y0; y < y1; ++y) {
            const int* row = &column[static_cast<std::size_t>(y * w)];
            int last = far;
            for (int x = 0; x < w; ++x) {
                last = row[x] < far * far ? 0 : std::min(last + 1, far);
                gap[static_cast<std::size_t>(x)] = last;
            }
            last = far;
            for (int x = w - 1; x >= 0; --x) {
                last = row[x] < far * far ? 0 : std::min(last + 1, far);
                gap[static_cast<std::size_t>(x)] = std::min(gap[static_cast<std::size_t>(x)], last);
            }
            for (int x = 0; x < w; ++x) {
                int best = row[x];
                if (gap[static_cast<std::size_t>(x)] == far) {
                    grid[static_cast<std::size_t>(y * w + x)] = static_cast<float>(best);
                    continue;  // no set texel within reach
                }
                for (int dx = 1; dx <= reach && dx * dx < best; ++dx) {
                    if (x >= dx) {
                        best = std::min(best, dx * dx + row[x - dx]);
                    }
                    if (x + dx < w) {
                        best = std::min(best, dx * dx + row[x + dx]);
                    }
                }
                grid[static_cast<std::size_t>(y * w + x)] = static_cast<float>(best);
            }
        }
    });
    return grid;
}


// The field, a texel at a time.
Rgba8Image plain_field(const Rgba8Image& src, float opaque) {
    constexpr int kScale = 4;
    const int w = src.width * kScale;
    const int h = src.height * kScale;
    auto texel = [&](int x, int y, int c) {
        x = std::clamp(x, 0, src.width - 1);
        y = std::clamp(y, 0, src.height - 1);
        return static_cast<float>(
            src.pixels[static_cast<std::size_t>((y * src.width + x) * 4 + c)]
        );
    };
    // The glyphs' shape: at least half as opaque as the glyph is nearby (a source texel's 5 x 5
    // neighbourhood), so a font that fades its glyphs downwards in their alpha keeps its lower part
    // and one that does not keeps its weight; below a 32nd of opaque is always outside.
    std::vector<float> local(static_cast<std::size_t>(src.width * src.height));
    for (int y = 0; y < src.height; ++y) {
        for (int x = 0; x < src.width; ++x) {
            float m = 0.0f;
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    m = std::max(m, texel(x + dx, y + dy, 3));
                }
            }
            local[static_cast<std::size_t>(y * src.width + x)] = m;
        }
    }
    auto local_at = [&](int x, int y) {
        x = std::clamp(x, 0, src.width - 1);
        y = std::clamp(y, 0, src.height - 1);
        return local[static_cast<std::size_t>(y * src.width + x)];
    };
    // The glyphs' shape is read through a Catmull-Rom cubic of the alpha, not the bilinear filter:
    // a bilinear edge bends at every source texel, so a 16-pixel glyph drawn large gets lumpy
    // curves (the save list's planet names). The cubic's curves are smooth across texels, and
    // it passes through every texel, so thin strokes, accents and the TM sign keep their weight.
    auto smooth_alpha = [&](int x0, int y0, float fx, float fy) {
        const auto weights = [](float t, float* out) {
            const float t2 = t * t;
            const float t3 = t2 * t;
            out[0] = (-t3 + 2.0f * t2 - t) * 0.5f;
            out[1] = (3.0f * t3 - 5.0f * t2 + 2.0f) * 0.5f;
            out[2] = (-3.0f * t3 + 4.0f * t2 + t) * 0.5f;
            out[3] = (t3 - t2) * 0.5f;
        };
        float wx[4];
        float wy[4];
        weights(fx, wx);
        weights(fy, wy);
        float sum = 0.0f;
        for (int j = 0; j < 4; ++j) {
            float row = 0.0f;
            for (int i = 0; i < 4; ++i) {
                row += wx[i] * texel(x0 - 1 + i, y0 - 1 + j, 3);
            }
            sum += wy[j] * row;
        }
        return sum;
    };
    Rgba8Image out(w, h);
    std::vector<std::uint8_t> inside(static_cast<std::size_t>(w * h)),
        outside(static_cast<std::size_t>(w * h));
    // Each field column's two source columns and its weight, the same in every row.
    std::vector<int> column0(static_cast<std::size_t>(w));
    std::vector<float> column_weight(static_cast<std::size_t>(w));
    for (int x = 0; x < w; ++x) {
        const float sx = (static_cast<float>(x) + 0.5f) / kScale - 0.5f;
        column0[static_cast<std::size_t>(x)] = static_cast<int>(std::floor(sx));
        column_weight[static_cast<std::size_t>(x)] = sx - std::floor(sx);
    }
    in_bands(h, [&](int band_begin, int band_end) {
        for (int y = band_begin; y < band_end; ++y) {
            const float sy = (static_cast<float>(y) + 0.5f) / kScale - 0.5f;
            const int y0 = static_cast<int>(std::floor(sy));
            const float fy = sy - static_cast<float>(y0);
            for (int x = 0; x < w; ++x) {
                const int x0 = column0[static_cast<std::size_t>(x)];
                const float fx = column_weight[static_cast<std::size_t>(x)];
                // Only the alpha is filtered: the field is made from it alone.
                const float a00 = texel(x0, y0, 3), a10 = texel(x0 + 1, y0, 3);
                const float a01 = texel(x0, y0 + 1, 3), a11 = texel(x0 + 1, y0 + 1, 3);
                const float alpha = smooth_alpha(x0, y0, fx, fy);
                const std::size_t i = static_cast<std::size_t>(y * w + x);
                // R: the glyph's own opacity here, from the nearest opaque-enough texel of the four (so
                // it holds up to the edge instead of fading with the filter), 0..1 as 0..255.
                const float near_alpha = std::max(std::max(a00, a10), std::max(a01, a11));
                const float near_local =
                    (local_at(x0, y0) * (1.0f - fx) + local_at(x0 + 1, y0) * fx) * (1.0f - fy)
                    + (local_at(x0, y0 + 1) * (1.0f - fx) + local_at(x0 + 1, y0 + 1) * fx) * fy;
                const float edge = std::max(near_local * 0.5f, opaque / 32.0f);
                const float own = alpha >= edge
                                      ? std::max(alpha, std::min(near_alpha, alpha * 2.0f))
                                      : near_alpha;
                out.pixels[i * 4 + 0] =
                    static_cast<std::uint8_t>(std::clamp(own / opaque, 0.0f, 1.0f) * 255.0f + 0.5f);
                out.pixels[i * 4 + 1] = 0;
                out.pixels[i * 4 + 2] = 0;
                inside[i] = alpha >= edge;
                outside[i] = !inside[i];
            }
        }
    });
    const float spread = 2.0f * kScale;  // two source texels either side of the edge
    const std::vector<float> to_inside = distance_2d(inside, w, h, 2 * kScale);
    const std::vector<float> to_outside = distance_2d(outside, w, h, 2 * kScale);
    in_bands(h, [&](int band_begin, int band_end) {
        for (std::size_t i = static_cast<std::size_t>(band_begin * w);
             i < static_cast<std::size_t>(band_end * w);
             ++i) {
            const float signed_distance =
                inside[i] ? std::sqrt(to_outside[i]) : -std::sqrt(to_inside[i]);
            const float value = 0.5f + signed_distance / (2.0f * spread);
            out.pixels[i * 4 + 3] =
                static_cast<std::uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    });
    return out;
}

enum class Page { Glyphs, Noise, Blank, Full };

Rgba8Image page(int w, int h, Page kind, int most, std::mt19937& random) {
    Rgba8Image out(w, h);
    const auto below = [&](int n) { return static_cast<int>(random() % static_cast<unsigned>(n)); };
    const auto alpha = [&](int x, int y) -> std::uint8_t& {
        return out.pixels[static_cast<std::size_t>((y * w + x) * 4 + 3)];
    };
    for (std::uint8_t& byte : out.pixels) {
        byte = static_cast<std::uint8_t>(below(256));
    }
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            alpha(x, y) = static_cast<std::uint8_t>(
                kind == Page::Noise ? below(most + 1) : kind == Page::Full ? most : 0
            );
        }
    }
    if (kind == Page::Glyphs) {
        // Strokes with soft ends, some fading downwards, with room between them.
        for (int stroke = 0; stroke < w * h / 48 + 1; ++stroke) {
            const int x0 = below(w), y0 = below(h), dx = below(3) - 1, dy = below(3) - 1;
            const int length = 2 + below(9), fade = below(3) * most / 32;
            for (int i = 0; i < length; ++i) {
                const int x = x0 + dx * i, y = y0 + dy * i;
                if (x >= 0 && x < w && y >= 0 && y < h) {
                    const int a = (i == 0 || i == length - 1 ? most / 2 : most) - fade * i;
                    alpha(x, y) = static_cast<std::uint8_t>(std::max(a, 0));
                }
            }
        }
    }
    return out;
}

}  // namespace

// The pool's threads round for good as the thread that starts them, the game's: a field made first, which starts
// them, must leave that so (the mobys' poses changed by a bit when it did not).
void pool_keeps_the_callers_rounding() {
    const openrac::ps2::lanes::CutRounding as_the_game;
    openrac::renderer::glyph_field(Rgba8Image(16, 8), 128.0f);
    std::atomic<int> nearest{0};
    openrac::parallel::for_each(64, [&](std::size_t) {
        volatile float one = 1.0f, tiny = 0.99f * 1.1920929e-7f;
        nearest += one + tiny != 1.0f;
        std::this_thread::sleep_for(std::chrono::microseconds(200));  // so that every thread takes some
    });
    CHECK(nearest == 0);
}

int main(int argc, char**) {
    pool_keeps_the_callers_rounding();  // first: it starts the pool
    std::mt19937 random(7);
    constexpr int kSizes[][2] = {{256, 128}, {128, 256}, {64, 64}, {37, 21}, {16, 5}, {5, 16},
                                 {3, 3},     {2, 1},     {1, 2},   {1, 1},   {1, 40}, {40, 1}};
    for (const auto& size : kSizes) {
        for (const Page kind : {Page::Glyphs, Page::Noise, Page::Blank, Page::Full}) {
            for (const int most : {128, 255}) {
                for (int round = 0; round < (kind == Page::Glyphs || kind == Page::Noise ? 4 : 1); ++round) {
                    const Rgba8Image source = page(size[0], size[1], kind, most, random);
                    const auto opaque = static_cast<float>(most);
                    const Rgba8Image plain = plain_field(source, opaque);
                    const Rgba8Image made = openrac::renderer::glyph_field(source, opaque);
                    CHECK(made.width == plain.width && made.height == plain.height);
                    CHECK(made.pixels == plain.pixels);
                }
            }
        }
    }
    if (argc > 1) {
        const Rgba8Image source = page(256, 128, Page::Glyphs, 128, random);
        const auto time = [&](const char* name, auto make) {
            double best = 1e9;
            for (int i = 0; i < 20; ++i) {
                const auto start = std::chrono::steady_clock::now();
                const Rgba8Image field = make(source, 128.0f);
                best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
            }
            std::printf("%s: %.2f ms\n", name, best);
        };
        time("plain", plain_field);
        time("glyph_field", openrac::renderer::glyph_field);
    }
    return openrac::test::result();
}
