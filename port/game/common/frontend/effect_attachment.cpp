// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Captured effect anchors (effect_attachment.h), independent of mesh selection and live RAM.
#include "game/common/frontend/effect_attachment.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

#include "game/common/frontend/geometry.h"
#include "game/common/frontend/split_motion.h"
#include "game/common/profile.h"
#include "polaris/core/renderer.h"

namespace openrac::frontend {
namespace {

// Maximum per-tick displacement accepted as retained particle history, in world units.
constexpr float kMaximumEffectStep = 4.0f;

// How far a corner may move apart from the quad's centre in a tick, as a share of the quad's
// diagonal, for the last tick's corners to be the same quad's (a turn of up to 60 degrees).
// A callback numbers its quads in draw order, so when the game skips one, the next quad takes its
// id. Blarg's tube panes then take the corners of a pane at an angle to them, which move apart by
// about the whole diagonal (measured).
constexpr float kMaximumCornerSpread = 0.5f;

// The squared distance within which two corners are one point: a thousandth of a unit.
constexpr float kSameCorner = 1e-6f;

// Returns the squared length of the XYZ difference of `a` and `b`.
float distance_squared(const renderer::Vec3& a, const renderer::Vec3& b) {
    float sum = 0.0f;

    // Only XYZ counts; the homogeneous coordinate is not a place.
    for (std::size_t axis = 0; axis < a.size(); ++axis) {
        sum += (a[axis] - b[axis]) * (a[axis] - b[axis]);
    }

    return sum;
}

// Returns the XYZ of `corner`.
renderer::Vec3 place_of(const float (&corner)[4]) {
    return {corner[0], corner[1], corner[2]};
}

// Returns the XYZ of `corner`.
renderer::Vec3 place_of(const std::array<float, 4>& corner) {
    return {corner[0], corner[1], corner[2]};
}

// ---- Picture slices ----

// Checks for a flat tint and a rectangular texture crop centred across the picture.
bool is_picture_slice(const renderer::EffectQuad& quad) {
    const auto& colour = quad.rgba;
    const auto& uv = quad.st;

    // The strip's upper pair is 0 and 1, its lower pair 2 and 3.
    const bool uniform = colour[0] == colour[1] && colour[0] == colour[2] && colour[0] == colour[3];
    const bool rows = uv[0][1] == uv[1][1] && uv[2][1] == uv[3][1];
    const bool columns = uv[0][0] == uv[2][0] && uv[1][0] == uv[3][0];

    return uniform && rows && columns && uv[0][0] + uv[1][0] == 1.0f;
}

// Checks whether a full-width slice meets a tinted inset band of the same picture.
bool share_picture(const renderer::EffectQuad& above, const renderer::EffectQuad& below) {
    // Only consecutive draws from one callback owner in one view can share a moving cut.
    if (above.parent == 0 || above.parent != below.parent || above.view != below.view
        || above.texture != below.texture || above.image != below.image
        || above.rgba[0] == below.rgba[0]) {
        return false;
    }

    // Either side of the cut can be the band, and the picture can be mirrored.
    const float first = above.st[1][0] - above.st[0][0];
    const float second = below.st[1][0] - below.st[0][0];
    const bool full_width = std::abs(first) == 1.0f || std::abs(second) == 1.0f;

    // The other slice must have a smaller span in the same direction.
    if (!full_width || first * second <= 0 || first * second >= 1) {
        return false;
    }

    // Both ends of the lower edge (2, 3) meet the upper edge (0, 1) in world space.
    return is_picture_slice(above) && is_picture_slice(below)
           && place_of(above.corner[2]) == place_of(below.corner[0])
           && place_of(above.corner[3]) == place_of(below.corner[1]);
}

// ---- Quad motion ----

// Returns the step of the centre used for both loose quads and weather.
renderer::Vec3 centre_step(const float (&current)[4][4], const QuadHistory::Corners& previous) {
    renderer::Vec3 step{};

    // Opposite strip corners give each quad's centre without depending on sprite orientation.
    // Half the sum of corners 0 and 3 is the centre; the step is the change of that centre.
    for (std::size_t axis = 0; axis < step.size(); ++axis) {
        step[axis] =
            (current[0][axis] + current[3][axis] - previous[0][axis] - previous[3][axis]) * 0.5f;
    }

    return step;
}

// Checks whether `previous` holds the corners of `current` before its centre moved by `step`.
// It is another quad when a corner moves apart from the centre by more than kMaximumCornerSpread of
// the diagonal, or when a last corner lies on another of this tick's corners: a neighbour that
// shares an edge with the quad (the panes of a ring of glass, each turned a little from the last).
bool same_shaped_quad(
    const float (&current)[4][4],
    const std::array<std::array<float, 4>, 4>& previous,
    const renderer::Vec3& step
) {
    const float diagonal = distance_squared(place_of(current[0]), place_of(current[3]));
    const float limit = kMaximumCornerSpread * kMaximumCornerSpread * diagonal;

    // Each corner's own move, less the centre's, is how far it moved apart from the rest.
    for (std::size_t corner = 0; corner < previous.size(); ++corner) {
        const renderer::Vec3 now = place_of(current[corner]);
        const renderer::Vec3 last = place_of(previous[corner]);
        const renderer::Vec3 moved{now[0] - last[0], now[1] - last[1], now[2] - last[2]};

        // A corner that left the others is a corner of another quad.
        if (distance_squared(moved, step) > limit) {
            return false;
        }

        // A last corner on another corner of this tick belongs to a neighbour sharing that point.
        for (std::size_t other = 0; other < previous.size(); ++other) {
            const renderer::Vec3 point = place_of(current[other]);
            // Most corners are already too far apart along one axis.
            const float across = last[0] - point[0];

            // Only a last corner on a different corner can belong to a neighbour.
            if (other == corner || !(across * across < kSameCorner)
                || !(distance_squared(last, point) < kSameCorner)) {
                continue;
            }

            // A quad folded into a line can share this point with itself.
            if (!(distance_squared(point, now) < kSameCorner)) {
                return false;
            }
        }
    }

    return true;
}

// Checks for identical corner bits, including the signs of zero and the payloads of NaNs.
bool same_bits(const QuadHistory::Corners& left, const QuadHistory::Corners& right) {
    return std::ranges::equal(std::as_bytes(std::span(left)), std::as_bytes(std::span(right)));
}

// Hashes independent places together so each byte waits only for the previous byte of its own quad.
template <std::size_t Count>
std::array<std::uint64_t, Count> hash_places(
    const std::array<const QuadHistory::Corners*, Count>& places
) {
    // The offset basis and prime for 64-bit FNV-1a.
    constexpr std::uint64_t kOffset = 0xCBF29CE484222325ull;
    constexpr std::uint64_t kPrime = 0x100000001B3ull;
    std::array<std::uint64_t, Count> hashes{};

    hashes.fill(kOffset);

    // Each float contributes its low byte first, including the homogeneous coordinates.
    for (std::size_t byte = 0; byte < sizeof(QuadHistory::Corners); ++byte) {
        // Reverse the bytes within each float on a big-endian host.
        const std::size_t offset =
            std::endian::native == std::endian::little ? byte : byte ^ (sizeof(float) - 1);

        // Interleave the multiplies without changing the order within any one hash.
        for (std::size_t n = 0; n < Count; ++n) {
            const auto bytes = std::as_bytes(std::span(*places[n]));

            hashes[n] = (hashes[n] ^ std::to_integer<std::uint8_t>(bytes[offset])) * kPrime;
        }
    }

    return hashes;
}

// Fills the place keys in draw order, leaving any short tail to the single-place lookup.
void index_places(std::span<QuadHistory::Entries::value_type> entries) {
    // Four independent multiplies can overlap on a core without vector instructions.
    constexpr std::size_t kGroup = 4;

    // Take complete groups until only the tail remains.
    while (entries.size() >= kGroup) {
        std::array<const QuadHistory::Corners*, kGroup> places{};

        // The corners sit beside their keys.
        for (std::size_t n = 0; n < kGroup; ++n) {
            places[n] = &entries[n].second;
        }

        const auto hashes = hash_places(places);

        // The lookup table needs each key beside the corners it names.
        for (std::size_t n = 0; n < kGroup; ++n) {
            entries[n].first = hashes[n];
        }

        entries = entries.subspan(kGroup);
    }

    // Fewer than four places remain.
    for (auto& [key, corners] : entries) {
        key = quad_place(corners);
    }
}

}  // namespace

void QuadHistory::clear() {
    m_entries.clear();
    m_slots.clear();
    m_place_by_draw.clear();
    m_corner_draws.clear();
    forget_matches();
}

void QuadHistory::capture_places(std::span<renderer::EffectQuad> quads) {
    clear();
    std::size_t previous = 0;

    // Only shaped quads with a slot can move by their corners.
    for (std::size_t n = 0; n < quads.size(); ++n) {
        const renderer::EffectQuad& quad = quads[n];

        // Sprites and unnamed draws also separate runs of slices.
        if (quad.id == 0 || quad.rigid) {
            previous = n + 1;
            continue;
        }

        // A cut can drop the id below, and a photo pose can move the corners after capture.
        m_entries.emplace_back(0, std::bit_cast<Corners>(quad.corner));

        // A tick of sprites alone needs no place table.
        if (m_place_by_draw.empty()) {
            m_place_by_draw.resize(quads.size());
        }

        m_place_by_draw[n] = m_entries.size();

        // Only world pictures drawn from an image or panel have these cuts.
        if (quad.untextured || quad.frame_copy || quad.kept_picture != 0 || quad.sky
            || quad.key != 0 || (quad.texture == 0 && quad.image == 0)) {
            previous = n + 1;
            continue;
        }

        const std::size_t first = n;

        // A blend can take several passes over the same quad. All share one motion slot.
        while (n + 1 < quads.size() && quads[n + 1].motion_key() == quad.motion_key()) {
            const Corners next = std::bit_cast<Corners>(quads[n + 1].corner);
            const Corners& current = m_entries.back().second;

            // Different corner bits can still have the same place hash.
            if (!same_bits(current, next) && quad_place(current) != quad_place(next)) {
                break;
            }

            ++n;
            m_place_by_draw[n] = m_entries.size();
        }

        // A rolling band moves the cut through the picture and can take another slice's slot.
        // Its corners belong to this tick's crop. The camera and any anchor still move normally.
        if (previous < first && share_picture(quads[previous], quad)) {
            // Neither side of the cut can supply corners to the next tick's occupant.
            for (renderer::EffectQuad& slice : quads.subspan(previous, n + 1 - previous)) {
                slice.id = 0;
            }
        }

        previous = first;
    }
}

void QuadHistory::capture_corners(
    std::span<const renderer::EffectQuad> quads, const SplitMotion* views
) {
    clear();

    // Only ids left after resolving picture slices can supply motion.
    for (std::size_t n = 0; n < quads.size(); ++n) {
        const renderer::EffectQuad& quad = quads[n];

        // A camera cut drops its own view's history.
        if (quad.id != 0 && (!views || quad.view == 0 || views->follows(quad.view))) {
            m_entries.emplace_back(quad.motion_key(), std::bit_cast<Corners>(quad.corner));
            m_corner_draws.push_back(n);
        }
    }
}

std::size_t QuadHistory::slot(std::uint64_t key) const {
    // Take the high bits of a Fibonacci hash so aligned ids and different views spread out.
    constexpr std::uint64_t kMultiplier = 0x9E3779B97F4A7C15ull;
    const std::size_t mask = m_slots.size() - 1;
    std::size_t n = (key * kMultiplier) >> std::countl_zero(mask);

    // At most half the slots are occupied, so a missing key always reaches an empty slot.
    while (m_slots[n] != 0 && m_entries[m_slots[n] - 1].first != key) {
        n = (n + 1) & mask;
    }

    return n;
}

void QuadHistory::index() {
    // Later frames of the same picture share the first frame's index.
    if (m_entries.empty() || !m_slots.empty()) {
        return;
    }

    // Leave at least one empty slot per entry for linear probing.
    m_slots.resize(std::bit_ceil(m_entries.size() * 2));

    // Motion keys came from the capture. Only shaped places need hashes.
    if (m_corner_draws.empty()) {
        index_places(m_entries);
    }

    // A repeated motion key takes the last pass's corners.
    for (std::size_t n = 0; n < m_entries.size(); ++n) {
        std::size_t& entry = m_slots[slot(m_entries[n].first)];

        // An earlier pass of a motion key must never match by draw order.
        if (entry != 0 && !m_corner_draws.empty()) {
            m_entries[entry - 1].first = 0;
        }

        entry = n + 1;
    }
}

std::uint64_t QuadHistory::place(std::size_t draw, const Corners& corners) const {
    // Sprites can change shape and multiple passes can share one captured place.
    if (!m_slots.empty() && draw < m_place_by_draw.size() && m_place_by_draw[draw] != 0) {
        const auto& [key, captured] = m_entries[m_place_by_draw[draw] - 1];

        // A photo pose can change even one bit of a corner after capture.
        if (same_bits(captured, corners)) {
            return key;
        }
    }

    return quad_place(corners);
}

void QuadHistory::match(
    std::span<const renderer::EffectQuad> quads,
    const QuadHistory& last_places,
    const QuadHistory& places
) {
    // Later frames change the fraction of the motion, but keep its two ends.
    if (m_slots.empty() || m_corner_draws.empty() || !m_matches.empty()) {
        return;
    }

    m_matches.resize(quads.size());
    std::size_t next = 0;

    // A run in draw order needs only its first lookup, even after an insertion or deletion.
    for (std::size_t n = 0; n < quads.size(); ++n) {
        const renderer::EffectQuad& quad = quads[n];

        // Unnamed quads cannot take another draw's corners.
        if (quad.id == 0) {
            continue;
        }

        const std::uint64_t key = quad.motion_key();

        // A change of order or an earlier pass of a repeated key needs the full lookup.
        if (next == m_entries.size() || m_entries[next].first != key) {
            const std::size_t entry = m_slots[slot(key)];

            // A new quad does not consume the next draw of the previous picture.
            if (entry == 0) {
                continue;
            }

            next = entry - 1;
        }

        const std::size_t source = next++;
        const auto& previous = m_entries[source].second;

        // A callback can give a stationary quad another quad's slot when it skips a draw.
        if (keeps_place(quad, previous, last_places, places, {m_corner_draws[source], n})) {
            continue;
        }

        m_matches[n] = source + 1;
    }
}

void QuadHistory::blend(renderer::EffectQuad& quad, std::size_t draw, float alpha) const {
    // A view without history or a slot without a match stays where it was captured.
    if (draw < m_matches.size() && m_matches[draw] != 0) {
        blend_effect_quad(quad, m_entries[m_matches[draw] - 1].second, alpha);
    }
}

QuadHistory::Entries::const_iterator QuadHistory::find(std::uint64_t key) const {
    // An empty capture has no table.
    if (m_slots.empty()) {
        return end();
    }

    const std::size_t entry = m_slots[slot(key)];

    // Zero marks a free slot.
    return entry == 0 ? end() : m_entries.begin() + static_cast<std::ptrdiff_t>(entry - 1);
}

std::uint64_t quad_place(const float (&corner)[4][4]) {
    return quad_place(std::bit_cast<QuadHistory::Corners>(corner));
}

std::uint64_t quad_place(const std::array<std::array<float, 4>, 4>& corner) {
    return hash_places(std::array{&corner}).front();
}

bool keeps_place(
    const renderer::EffectQuad& quad,
    const std::array<std::array<float, 4>, 4>& previous,
    const QuadHistory& last_places,
    const QuadHistory& places,
    std::pair<std::size_t, std::size_t> draws
) {
    // A sprite keeps its own shape and moves by its centre alone.
    if (quad.rigid) {
        return false;
    }

    const auto current = std::bit_cast<QuadHistory::Corners>(quad.corner);

    return last_places.contains(places.place(draws.second, current))
           || places.contains(last_places.place(draws.first, previous));
}

std::optional<EffectParent> captured_effect_parent(
    std::span<const host::LiveMoby> previous,
    std::span<const host::LiveMoby> current,
    std::uint32_t address,
    float alpha
) {
    // Only the same game address can carry geometry across captured ticks.
    const auto matches = [address](const host::LiveMoby& moby) {
        return moby.address == address;
    };
    const auto from = std::find_if(previous.begin(), previous.end(), matches);
    const auto to = std::find_if(current.begin(), current.end(), matches);

    // First appearances and deleted anchors have no adjacent transform pair.
    if (from == previous.end() || to == current.end()) {
        return std::nullopt;
    }

    // Reused slots and teleports cannot move an old display list with the new occupant.
    if (from->class_id != to->class_id || !same_moby(from->matrix, to->matrix)) {
        return std::nullopt;
    }

    return EffectParent{from->matrix, to->matrix, blend_matrix(from->matrix, to->matrix, alpha)};
}

void follow_effect_parent(renderer::EffectQuad& quad, const EffectParent& parent) {
    // Sprite offsets are world-space additions to the anchor's position, not local mesh vertices.
    // So are those of quads laid out around the anchor's place alone (a shield's ring).
    if (quad.rigid || quad.attachment_position_only) {
        // One displacement for every corner preserves sprite size and orientation.
        for (auto& corner : quad.corner) {
            // Only XYZ follows the anchor; the captured homogeneous coordinate remains unchanged.
            // Elements 12 to 14 of a column-major matrix are its translation.
            for (std::size_t axis = 0; axis < 3; ++axis) {
                corner[axis] += parent.drawn[12 + axis] - parent.current[12 + axis];
            }
        }

        return;
    }

    // Shaped callback geometry retains its local placement through the parent's displayed axes.
    for (auto& corner : quad.corner) {
        follow_moby(parent.current, parent.drawn, corner);
    }
}

void follow_strip_parent(float point[3], const EffectParent& parent, bool position_only) {
    // The anchor's move between the tick the strip was laid out at and the frame drawn.
    if (position_only) {
        // Elements 12 to 14 of a column-major matrix are its translation.
        for (std::size_t axis = 0; axis < 3; ++axis) {
            point[axis] += parent.drawn[12 + axis] - parent.previous[12 + axis];
        }

        return;
    }

    follow_moby(parent.previous, parent.drawn, point);
}

bool moves_weather_quad(const float (&current)[4][4], const QuadHistory::Corners& previous) {
    const renderer::Vec3 step = centre_step(current, previous);

    return renderer::dot(step, step) < kMaximumEffectStep * kMaximumEffectStep
           && same_shaped_quad(current, previous, step);
}

void blend_effect_quad(
    renderer::EffectQuad& quad, const std::array<std::array<float, 4>, 4>& previous, float alpha
) {
    const renderer::Vec3 step = centre_step(quad.corner, previous);

    // A freed slot can name an unrelated particle on its next appearance.
    if (!(renderer::dot(step, step) < kMaximumEffectStep * kMaximumEffectStep)) {
        return;
    }

    // Random sprite rotations must retain their current shape instead of shrinking between angles.
    if (quad.rigid) {
        // Each corner moves back by the centre's step still to come at `alpha`.
        for (auto& corner : quad.corner) {
            // Only XYZ moves; the homogeneous coordinate stays as captured.
            for (std::size_t axis = 0; axis < step.size(); ++axis) {
                corner[axis] -= step[axis] * (1.0f - alpha);
            }
        }

        return;
    }

    // An id that moved to another quad of the same callback names a quad of another shape.
    if (!same_shaped_quad(quad.corner, previous, step)) {
        return;
    }

    // Shaped effects interpolate all four homogeneous coordinates as the captured quad did.
    for (std::size_t corner = 0; corner < previous.size(); ++corner) {
        // Each coordinate of the corner moves from its previous value by `alpha` of the change.
        for (std::size_t axis = 0; axis < previous[corner].size(); ++axis) {
            quad.corner[corner][axis] =
                previous[corner][axis]
                + (quad.corner[corner][axis] - previous[corner][axis]) * alpha;
        }
    }
}

}  // namespace openrac::frontend
