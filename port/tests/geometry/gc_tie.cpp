// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Going Commando's ties on synthetic data: a class of one packet with one strip, its colour remap,
// and the gameplay file's instances and colour slots.

#include "assets/geometry/gc_tie.h"

#include "tests/check.h"

using namespace openrac::assets;

namespace {

constexpr std::size_t kPackets = 0x80, kPacket = 0xa0, kAdGif = 0x140, kNormals = 0x200;

// Four vertices in one strip of material 0, the third blended of slots 0 and 1.
ByteWriter tie_class() {
    ByteWriter w;
    w.put_bytes(std::vector<u8>(0x400));
    w.put_at<u32>(0x00, kPackets);
    w.put_at<u8>(0x0c, 1);
    w.put_at<u8>(0x0f, 1);
    w.put_at<u32>(0x1c, kAdGif);
    w.put_at<u16>(0x2a, 0x40);  // the remap, after the normals
    w.put_at<u32>(0x34, kNormals);
    w.put_at<u16>(0x38, 2);
    w.put_at<u16>(0x3c, 0x10);
    w.put_at<f32>(0x40, 2.0f);
    w.put_at<u32>(0x4c, 0x80112233);

    // The packet: control of 3 quadwords and a strip's word, then 4 vertices.
    w.put_at<u32>(kPackets, kPacket - kPackets);
    w.put_at<u8>(kPackets + 8, 3);
    w.put_at<u8>(kPackets + 9, 4);
    w.put_at<u8>(kPackets + 10, 4);
    w.put_at<u8>(kPacket + 0x23, 1);
    w.put_at<u8>(kPacket + 0x28, 12);
    w.put_at<u8>(kPacket + 0x2c, 4);  // the strip: 4 vertices at address 6
    w.put_at<u8>(kPacket + 0x2e, 6);
    for (std::size_t v = 0; v < 4; ++v) {
        const std::size_t at = kPacket + 0x30 + v * 16;
        w.put_at<s16>(at, static_cast<s16>((v & 1) * 1024));
        w.put_at<s16>(at + 2, static_cast<s16>((v >> 1) * 1024));
        w.put_at<u16>(at + 6, static_cast<u16>(7 + v * 3));
        w.put_at<s16>(at + 8, 4096);
        w.put_at<s16>(at + 12, 4096);
    }

    w.put_at<s32>(kAdGif + 0x30, 1);  // clamped on S
    w.put_at<u8>(kAdGif + 0x38, 0x08);
    w.put_at<s32>(kAdGif + 0x40, 0x20);  // blended to the source colour
    w.put_at<u32>(kAdGif + 0x44, 0x80);
    w.put_at<u8>(kAdGif + 0x48, 0x42);
    w.put_at<u16>(kNormals + 6, 0x4000);
    w.put_at<s16>(kNormals + 8, 5);

    // The remap: one chunk of two quadwords, two copies (slot 0 to vertices 0 and 1), one half
    // (vertex 2) and nothing (vertex 3).
    const std::size_t remap = kNormals + 0x40, chunk = remap + 32;
    w.put_at<u8>(remap, 2);
    w.put_at<u16>(chunk, 8);
    w.put_at<u16>(chunk + 2, 4);
    w.put_at<u16>(chunk + 10, 2);
    w.put_at<u16>(chunk + 12, 1);
    w.put_at<u16>(chunk + 18, 0 << 2);
    w.put_at<u16>(chunk + 22, 1 << 2);
    w.put_at<u32>(chunk + 24, 0u << 23 | 1u << 14 | 2u << 2);
    w.put_at<u16>(chunk + 28, 3 << 2);
    return w;
}

}  // namespace

int main() {
    const ByteWriter blob = tie_class();
    const gc::TieClass tie = gc::parse_tie_class(blob.bytes());
    CHECK(tie.mesh.vertices.size() == 4 && tie.mesh.triangles.size() == 2);
    CHECK((tie.colour == std::vector<u32>{0, 1, 2, 3}));
    CHECK(tie.materials.size() == 1 && tie.materials[0].clamp == 1 && tie.materials[0].opaque);
    CHECK(tie.mesh.vertices[1].position[0] == 2.0f && tie.mesh.vertices[2].position[1] == 2.0f);
    CHECK(tie.mesh.triangles[0].texture == 0);

    const gc::TieLighting light = gc::parse_tie_lighting(blob.bytes());
    CHECK((light.normals == std::vector<u16>{0x4000, 0}));
    CHECK((light.vertices
           == std::vector<u16>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 2, 0, 1, 0, 0, 0, 0, 0, 0, 0}));
    CHECK(light.flat == 0x80112233u && light.positions.size() == 6 && light.positions[3] == 5);

    ByteWriter bad = tie_class();
    bad.put_at<u8>(kPacket + 0x2c, 5);  // the strip asks for a vertex there is not
    bool refused = false;
    try {
        gc::parse_tie_class(bad.bytes());
    } catch (const AssetError&) {
        refused = true;
    }
    CHECK(refused);

    ByteWriter gameplay;
    gameplay.put_bytes(std::vector<u8>(0x300));
    gameplay.put_at<u32>(0x34, 0x100);
    gameplay.put_at<s32>(0x100, 1);
    gameplay.put_at<s32>(0x110, 1234);
    gameplay.put_at<s32>(0x160, 3);
    gameplay.put_at<u32>(0x94, 0x200);
    gameplay.put_at<s16>(0x200, 0);
    gameplay.put_at<u16>(0x202, 4);
    gameplay.put_at<u32>(0x204, 0x01002010);  // the base colour, the slots halved
    gameplay.put_at<u16>(0x208, 0x8000 | 31);
    gameplay.put_at<u16>(0x20a, 2 << 5);
    gameplay.put_at<s16>(0x20c, -1);
    const auto ties = gc::parse_tie_instances(gameplay.bytes());
    CHECK(ties.size() == 1 && ties[0].o_class == 1234 && ties[0].directional_lights == 3);
    const auto slots = gc::parse_tie_slots(gameplay.bytes());
    CHECK(slots.size() == 1 && (slots.at(0) == std::vector<u32>{0xc000208c, 0x80002810}));
    return openrac::test::result();
}
