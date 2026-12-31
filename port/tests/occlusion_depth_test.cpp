// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// scene/occlusion_depth.h: a box it calls hidden has no point that a ray from the camera reaches past
// the terrain, over random hills, holes and cameras, but for the few seen through a gap narrower than
// a cell; and it does find boxes.
#include "scene/occlusion_depth.h"

#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

using openrac::renderer::Mat4;
using openrac::renderer::Vec3;
using openrac::scene::OcclusionDepth;

namespace {

Vec3 minus(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// Whether a triangle lies between the eye and the point.
bool blocked(const Vec3& eye, const Vec3& to, const std::vector<Vec3>& p, const std::vector<std::uint32_t>& index) {
    const Vec3 d = minus(to, eye);
    for (std::size_t t = 0; t < index.size(); t += 3) {
        const Vec3 e1 = minus(p[index[t + 1]], p[index[t]]), e2 = minus(p[index[t + 2]], p[index[t]]);
        const Vec3 h = cross(d, e2);
        const float det = dot(e1, h);
        if (std::abs(det) < 1e-9f) continue;
        const Vec3 s = minus(eye, p[index[t]]);
        const float u = dot(s, h) / det;
        const Vec3 q = cross(s, e1);
        const float v = dot(d, q) / det, at = dot(e2, q) / det;
        if (u >= -1e-4f && v >= -1e-4f && u + v <= 1.0002f && at > 0.0f && at < 1.0f) return true;
    }
    return false;
}

}  // namespace

int main() {
    std::mt19937 random(7);
    const auto some = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(random); };
    // A camera at the origin looking along -z, 90 by 59 degrees, turned about y and moved.
    const auto camera = [](const Vec3& eye, float turn) {
        const float c = std::cos(turn), s = std::sin(turn);
        const Mat4 view{c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0, -(c * eye[0] - s * eye[2]), -eye[1],
                        -(s * eye[0] + c * eye[2]), 1};
        const Mat4 projection{1, 0, 0, 0, 0, 16.0f / 9.0f, 0, 0, 0, 0, 0, -1, 0, 0, 0.1f, 0};
        return openrac::renderer::multiply(projection, view);
    };
    const Mat4 identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    auto depth = std::make_unique<OcclusionDepth>();
    int found = 0, wrong = 0, tested = 0;
    for (int round = 0; round < 120; ++round) {
        // Hills on a grid of 24 by 24, with some squares missing.
        constexpr int kSide = 24;
        std::vector<Vec3> p; std::vector<OcclusionDepth::Point> p4;
        std::vector<std::uint32_t> index;
        const float rough = some(1.0f, 14.0f);
        for (int z = 0; z <= kSide; ++z)
            for (int x = 0; x <= kSide; ++x)
                p.push_back({(x - kSide / 2) * 8.0f, some(-rough, rough), (z - kSide / 2) * 8.0f});
        for (int z = 0; z < kSide; ++z)
            for (int x = 0; x < kSide; ++x) {
                if (some(0, 1) < 0.05f) continue;
                const auto at = static_cast<std::uint32_t>(z * (kSide + 1) + x);
                index.insert(index.end(), {at, at + 1, at + kSide + 1, at + 1, at + kSide + 2, at + kSide + 1});
            }
        const Vec3 eye{some(-60, 60), some(0, 18), some(-60, 60)};
        depth->begin(camera(eye, some(-3.1f, 3.1f)));
        for (const Vec3& at : p) p4.push_back({at[0], at[1], at[2], 0.0f});
        depth->add(p4, index, identity);
        if (depth->hidden({-1, -50, -1}, {1, -49, 1})) ++wrong;  // not finished yet
        depth->finish();
        for (int n = 0; n < 600; ++n) {
            const Vec3 low{some(-90, 90), some(-25, 10), some(-90, 90)};
            const Vec3 high{low[0] + some(0.1f, 8), low[1] + some(0.1f, 8), low[2] + some(0.1f, 8)};
            ++tested;
            if (!depth->hidden(low, high)) continue;
            ++found;
            // Points of the box that are on the screen.
            for (int k = 0; k < 40; ++k) {
                Vec3 at;
                for (unsigned a = 0; a < 3; ++a) {
                    const float f = k < 8 ? float(k >> a & 1) : some(0, 1);
                    at[a] = low[a] + f * (high[a] - low[a]);
                }
                if (!depth->hidden(at, at)) continue;  // off the screen
                if (!blocked(eye, at, p, index)) {
                    ++wrong;
                    break;
                }
            }
        }
    }
    std::printf("%d of %d boxes hidden, %d wrongly\n", found, tested, wrong);
    return wrong <= tested / 10000 && found > tested / 50 ? 0 : 1;
}
