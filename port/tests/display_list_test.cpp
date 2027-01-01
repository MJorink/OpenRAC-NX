// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The display lists of one picture (game/common/frontend/display_list.h) from invented DMA chains:
// a list copied as it was sent keeps its tags when the game clears its buffer or builds another
// list there before the picture is drawn, as Up Your Arsenal's split screen does.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "game/common/frontend/display_list.h"
#include "openrac/guest.h"
#include "polaris/core/frame/frame_record.h"
#include "tests/check.h"

// The scratchpad's base, which no chain here reads.
std::uint8_t* openrac_guest_base = nullptr;

namespace {

using openrac::frontend::capture_display_list;
using openrac::frontend::TickDisplayList;
using openrac::renderer::kDropped;

// The two list buffers of the invented memory.
constexpr std::uint32_t kA = 0x100, kB = 0x800;
// Bytes from one tag of a list to the next: the tag and one quadword of data.
constexpr std::uint32_t kStep = 0x20;

// Writes a list of `tags` tags at `root`: CNT tags of one quadword each, then an END.
void build(std::vector<std::uint8_t>& ram, std::uint32_t root, std::uint32_t tags) {
    // Each tag's first word: CNT with a quadword, or END at the last.
    for (std::uint32_t n = 0; n < tags; ++n) {
        const std::uint32_t word = n + 1 < tags ? 0x10000001u : 0x70000000u;

        std::memcpy(&ram[root + n * kStep], &word, sizeof word);
    }
}

// Records a World at each of `anchors`, in order.
openrac::renderer::FrameRecording recording(std::span<const std::uint32_t> anchors) {
    openrac::renderer::FrameRecording r;

    // Each player's view draws its world at a place of its list.
    for (const std::uint32_t anchor : anchors) {
        openrac::renderer::FrameCommand c;

        c.op = openrac::renderer::FrameOp::World;
        c.anchor = anchor;
        r.commands.push_back(c);
    }

    return r;
}

// Two players: the first view's buffer is cleared, for the list after the picture, before the
// picture is drawn. Every command still finds its tag.
void test_a_sent_list_outlives_its_buffer() {
    std::vector<std::uint8_t> ram(0x1000);

    build(ram, kA, 4);
    TickDisplayList sent = capture_display_list(ram, kA, {});

    build(ram, kB, 3);
    std::fill(ram.begin() + kA, ram.begin() + kA + 4 * kStep, std::uint8_t{0});
    const TickDisplayList picture = capture_display_list(ram, kB, std::move(sent));
    const std::uint32_t anchors[]{kA + kStep, kA + 3 * kStep, kB, kB + 2 * kStep};
    const auto places =
        openrac::renderer::place_commands(recording(anchors), picture.tag_addresses);

    CHECK(picture.root == kB);
    CHECK((places == std::vector<std::size_t>{1, 3, 4, 6}));
    CHECK(picture.tag_offsets.size() == 7);
    CHECK(std::ranges::is_sorted(picture.tag_offsets));
}

// Three players: the third view is built over the first one's buffer. Each view's commands go to
// its own list, though the first and the third share their addresses.
void test_two_views_in_one_buffer() {
    std::vector<std::uint8_t> ram(0x1000);

    build(ram, kA, 3);
    TickDisplayList sent = capture_display_list(ram, kA, {});

    build(ram, kB, 3);
    sent = capture_display_list(ram, kB, std::move(sent));
    std::fill(ram.begin() + kA, ram.begin() + kA + 3 * kStep, std::uint8_t{0});
    build(ram, kA, 2);
    const TickDisplayList picture = capture_display_list(ram, kA, std::move(sent));
    const std::uint32_t anchors[]{kA + 2 * kStep, kB + kStep, kA + kStep};
    const auto places =
        openrac::renderer::place_commands(recording(anchors), picture.tag_addresses);

    CHECK((places == std::vector<std::size_t>{2, 4, 7}));
    CHECK(std::ranges::find(places, kDropped) == places.end());
}

// A frame handed over in commands alone keeps its strips, each with what it was recorded with; those
// recorded in a player's view are that view's.
void test_strips_of_a_frame_without_a_list() {
    using openrac::renderer::FrameCommand;
    using openrac::renderer::FrameOp;

    openrac::renderer::FrameRecording r;

    r.strip_vertices.resize(7);
    r.strip_vertices[3].x = 5.0f;
    r.strip_vertices[3].q = 2.0f;
    // Where each was in the last picture, in the same order.
    r.strip_previous.resize(7);
    r.strip_previous[3] = {4.0f, 0.0f, 0.0f};
    // And where the picture that is projected on the second one was.
    r.picture_slides = {{.first = 3, .before = std::vector<openrac::renderer::Vec3>(4)}};
    r.picture_slides[0].before[1] = {0.5f, 0.0f, 1.0f};
    // One without a texture, and one of a frame copy, which has no image either.
    openrac::renderer::StripRecord first;

    first.count = 3;
    first.untextured = true;
    openrac::renderer::StripRecord second;

    second.first = 3;
    second.count = 4;
    second.frame_copy = true;
    second.fogged = second.fog_inverse = second.tested = second.projected = true;
    second.fog = {15000.0f, 60.0f, 0.0f, 255.0f};
    r.strips = {first, second};

    // Puts the command `op` of `index` at the end.
    const auto add = [&r](FrameOp op, std::uint32_t index) {
        FrameCommand c;

        c.op = op;
        c.index = index;
        r.commands.push_back(c);
    };

    add(FrameOp::Strip, 0);
    add(FrameOp::ViewBegin, 1);
    add(FrameOp::World, 0x1F);
    add(FrameOp::Strip, 1);
    add(FrameOp::ViewEnd, 0);
    add(FrameOp::Strip, 0);
    // One that the recording does not hold.
    add(FrameOp::Strip, 2);
    openrac::frontend::DecodedDisplayList decoded;

    openrac::frontend::take_recorded_strips(r, decoded);
    CHECK(decoded.strips.size() == 3 && decoded.strip_vertices.size() == 10);
    CHECK(decoded.strip_previous.size() == 10 && decoded.strip_previous[3][0] == 4.0f);
    CHECK(decoded.picture_slides.size() == 1);

    // It is of the strip in the player's view.
    if (decoded.picture_slides.size() == 1) {
        const auto& slide = decoded.picture_slides[0];

        CHECK(slide.first == 3 && slide.view == 2);
        CHECK(slide.before.size() == 4 && slide.before[1][0] == 0.5f);
    }

    // The strips are read only when all three are there.
    if (decoded.strips.size() == 3) {
        const auto& inside = decoded.strips[1];

        CHECK(decoded.strips[0].view == 0 && decoded.strips[2].view == 0);
        CHECK(decoded.strips[0].untextured && !decoded.strips[0].tested);
        CHECK(inside.view == 2 && inside.first == 3 && inside.count == 4);
        CHECK(inside.frame_copy && inside.tested && inside.fogged && inside.fog_inverse);
        // Over the depth in the world's units, not in the integer ones of a line over the depth.
        CHECK(inside.fog[0] == 15000.0f && inside.fog[1] == 60.0f);
        CHECK(!decoded.strips[0].projected && inside.projected);
        CHECK(decoded.strip_vertices[3].x == 5.0f);
        CHECK(decoded.strip_vertices[3].q == 2.0f && decoded.strip_vertices[4].q == 1.0f);
    }

    // The world's place is the caller's to find.
    CHECK(decoded.world_at == SIZE_MAX && decoded.splices.empty());
}

// A frame handed over in commands alone (Deadlocked's): its strips are drawn, a liquid's before the
// mobys, though no list has a place for them; the world's place stays as the list has it.
void test_strips_without_a_list() {
    openrac::renderer::FrameRecording r;
    openrac::frontend::DecodedDisplayList decoded;

    // A plain strip of three corners, then the same as a liquid.
    for (const bool liquid : {false, true}) {
        openrac::renderer::StripRecord strip;

        strip.first = static_cast<std::uint32_t>(r.strip_vertices.size());
        strip.count = 3;
        strip.untextured = true;
        strip.liquid = liquid;
        r.strip_vertices.resize(r.strip_vertices.size() + 3);
        r.strips.push_back(strip);
    }

    // The world, then each strip.
    for (const std::uint32_t n : {0u, 1u, 2u}) {
        openrac::renderer::FrameCommand c;

        c.op = n == 0 ? openrac::renderer::FrameOp::World : openrac::renderer::FrameOp::Strip;
        c.index = n == 0 ? 0 : n - 1;
        r.commands.push_back(c);
    }

    openrac::frontend::take_recorded_strips(r, decoded);

    CHECK(decoded.strips.size() == 2);
    CHECK(decoded.strip_vertices.size() == 6);
    CHECK(!decoded.strips[0].before_mobys && decoded.strips[1].before_mobys);
    CHECK(decoded.strips[1].first == 3);
    CHECK(decoded.world_at == SIZE_MAX && decoded.splices.empty());
}

// Each view of a split screen has a world of its own: a strip between it and its mobys is drawn
// before them, in the second view as in the first, and one after them is not.
void test_early_strips_of_each_view() {
    using openrac::renderer::FrameOp;

    openrac::renderer::FrameRecording r;
    openrac::renderer::StripRecord strip;

    strip.count = 3;
    strip.untextured = true;
    r.strip_vertices.resize(3);
    r.strips = {strip};

    // Both views alike.
    for (const std::uint32_t view : {0u, 1u}) {
        // The view's world, a strip, its mobys, a strip.
        for (const FrameOp op :
             {FrameOp::ViewBegin,
              FrameOp::World,
              FrameOp::Strip,
              FrameOp::WorldMobys,
              FrameOp::Strip,
              FrameOp::ViewEnd}) {
            openrac::renderer::FrameCommand c;

            c.op = op;
            c.index = op == FrameOp::ViewBegin ? view : 0;
            r.commands.push_back(c);
        }
    }

    openrac::frontend::DecodedDisplayList decoded;

    openrac::frontend::take_recorded_strips(r, decoded);
    CHECK(decoded.strips.size() == 4);

    // Two of each view, in call order.
    for (std::size_t i = 0; i < decoded.strips.size(); ++i) {
        CHECK(decoded.strips[i].view == i / 2 + 1);
        CHECK(decoded.strips[i].before_mobys == (i % 2 == 0));
    }
}

}  // namespace

// Runs the tests in order.
int main() {
    test_a_sent_list_outlives_its_buffer();
    test_two_views_in_one_buffer();
    test_strips_without_a_list();
    test_strips_of_a_frame_without_a_list();
    test_early_strips_of_each_view();

    return openrac::test::result();
}
