// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "assets/geometry/gc_tie.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace openrac::assets::gc {

namespace {

// The class header.
constexpr std::size_t kPackets = 0x00, kPacketCount = 0x0c, kTextureCount = 0x0f, kAdGifs = 0x1c,
                      kRemap = 0x2a, kNormals = 0x34, kSlotCount = 0x38, kFlags = 0x3c,
                      kScale = 0x40, kFlatColour = 0x4c;
constexpr std::size_t kAdGifSize = 0x50;
constexpr std::size_t kFlatSlot = 511;

// A packet's stored vertex: its position, the one or two GS addresses it is written to, and ST.
struct Stored {
    std::array<s16, 3> position;
    u16 first;
    std::array<s16, 3> stq;
    u16 second;

    bool same_data(const Stored& o) const { return position == o.position && stq == o.stq; }
};

static_assert(sizeof(Stored) == 0x10);

struct Strip {
    u8 count;
    u8 pad;
    u8 address;
    u8 winding;
};

// An A+D quadword of an ad-gif: the register's value and its address.
struct Register {
    s32 lo;
    s32 hi;
    u8 address;
};

Register register_at(ByteView ad_gif, std::size_t at) {
    return {ad_gif.s32_at(at), ad_gif.s32_at(at + 4), ad_gif.u8_at(at + 8)};
}

TieMaterial material_of(ByteView ad_gif) {
    TieMaterial m;
    const Register clamp = register_at(ad_gif, 0x30), alpha = register_at(ad_gif, 0x40);

    // CLAMP_1.
    if (clamp.address == 0x08) {
        m.clamp = int((clamp.lo & 3) == 1) | int((clamp.hi & 3) == 1) << 1;
    }

    // ALPHA_1, (A - B) * C + D: the source colour when A = B and D = Cs, or C = 1.0, A = Cs, B = D.
    if (alpha.address == 0x42) {
        const int a = alpha.lo & 3, b = alpha.lo >> 2 & 3, c = alpha.lo >> 4 & 3, d = alpha.lo >> 6 & 3;
        m.opaque = (a == b && d == 0) || (c == 2 && (alpha.hi & 0xff) == 0x80 && a == 0 && b == d);
    }

    return m;
}

// One vertex colour's makeup: a kind and up to four slots.
using Refs = std::array<u16, 5>;

// The LOD-0 remap, a makeup per vertex in the packets' order.
std::vector<Refs> vertex_refs(ByteView blob) {
    std::size_t at = std::size_t{blob.u32_at(kNormals)} + blob.u16_at(kRemap);
    const auto sizes = blob.read<std::array<u8, 32>>(at, "tie colour remap");
    at += sizes.size();
    std::vector<Refs> run;

    for (const u8 size : sizes) {
        if (size == 0) {
            break;
        }

        const ByteView chunk = blob.sub(at, std::size_t{size} * 16, "tie colour remap chunk");
        at += chunk.size();
        const auto lengths = chunk.read<std::array<u16, 8>>(0);
        const std::size_t first = run.size(), count = std::size_t{lengths[6]} * 4;
        run.resize(first + count);
        const auto put = [&](std::size_t to, Refs refs) {
            if (to >= count) {
                fail("tie colour remap writes past its chunk");
            }

            run[first + to] = refs;
        };
        const auto slot = [](u32 v) { return static_cast<u16>(v & 0x1ff); };
        std::size_t q = 16, end = q + lengths[0];

        for (; q < end; q += 4) {
            put(chunk.u16_at(q + 2) >> 2, {1, static_cast<u16>(chunk.u16_at(q) >> 2), 0, 0, 0});
        }

        for (q = end, end += lengths[1]; q < end; q += 4) {
            const u32 w = chunk.u32_at(q);
            put((w & 0x3ffc) >> 2, {2, slot(w >> 23), slot(w >> 14), 0, 0});
        }

        for (q = end, end += lengths[2]; q < end; q += 4) {
            const u32 w = chunk.u32_at(q);
            put((w & 0x3ffc) >> 2, {3, slot(w >> 14), slot(w >> 23), 0, 0});
        }

        for (q = end, end += lengths[3]; q < end; q += 8) {
            const auto v = chunk.read<std::array<u16, 4>>(q);
            put(v[3] >> 2, {4, static_cast<u16>(v[0] >> 2), static_cast<u16>(v[1] >> 2),
                            static_cast<u16>(v[2] >> 2), 0});
        }

        for (q = end, end += lengths[4]; q < end; q += 8) {
            const u32 w = chunk.u32_at(q);
            put(chunk.u16_at(q + 6) >> 2, {5, slot(w >> 2), slot(w >> 11), slot(w >> 20),
                                           static_cast<u16>(chunk.u16_at(q + 4) >> 2)});
        }

        for (q = end, end += lengths[5]; q < end; q += 2) {
            put(chunk.u16_at(q) >> 2, {});
        }
    }

    // A packet's vertices take the run from a multiple of four on.
    std::vector<Refs> out;
    std::size_t from = 0;
    const std::size_t table = blob.u32_at(kPackets);

    for (std::size_t p = 0; p < blob.u8_at(kPacketCount); ++p) {
        const std::size_t n = blob.u8_at(table + 16 * p + 10);

        if (from + n > run.size()) {
            fail("tie colour remap is shorter than the class's vertices");
        }

        out.insert(out.end(), run.begin() + static_cast<std::ptrdiff_t>(from),
                   run.begin() + static_cast<std::ptrdiff_t>(from + n));
        from += (n + 3) / 4 * 4;
    }

    return out;
}

std::vector<u16> slot_normals(ByteView blob) {
    std::vector<u16> out;

    for (std::size_t i = 0, n = blob.u16_at(kSlotCount); i < n; ++i) {
        out.push_back(blob.u16_at(std::size_t{blob.u32_at(kNormals)} + 8 * i + 6));
    }

    return out;
}

// Each vertex's normal: its slots' normals, weighed as their colours are.
std::vector<std::array<f32, 3>> vertex_normals(ByteView blob) {
    constexpr std::array<std::array<int, 4>, 6> weights =
        {{{0, 0, 0, 0}, {1, 0, 0, 0}, {1, 1, 0, 0}, {3, 1, 0, 0}, {2, 1, 1, 0}, {1, 1, 1, 1}}};
    const std::vector<u16> codes = slot_normals(blob);
    std::vector<std::array<f32, 3>> out;

    for (const Refs& refs : vertex_refs(blob)) {
        std::array<double, 3> sum{};

        for (std::size_t t = 0; t < 4; ++t) {
            const std::size_t slot = refs[t + 1];
            const int weight = weights[refs[0]][t];

            // Unmapped slots and the flat colour's have no direction.
            if (weight == 0 || slot >= codes.size() || slot == kFlatSlot) {
                continue;
            }

            const auto n = spherical_normal(static_cast<u8>(codes[slot] & 0xff),
                                            static_cast<u8>(codes[slot] >> 8));

            for (std::size_t k = 0; k < 3; ++k) {
                sum[k] += double{n[k]} * weight;
            }
        }

        const double length = std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
        std::array<f32, 3> unit{};

        for (std::size_t k = 0; k < 3 && length > 0; ++k) {
            unit[k] = static_cast<f32>(sum[k] / length);
        }

        out.push_back(unit);
    }

    return out;
}

// Replays one packet's GS writes in address order: a material takes 6 quadwords, a strip's GIF tag
// 1 and a vertex 3; a vertex may be written to two addresses. Anything missing is an error.
void read_packet(ByteView blob, std::size_t table, std::size_t number, u32 colour_base,
                 const std::vector<std::array<f32, 3>>& normals, TieClass& out) {
    const ByteView entry = blob.sub(table + number * 16, 16, "tie packet entry");
    const std::size_t start = table + entry.u32_at(0);
    const ByteView control = blob.sub(start, std::size_t{entry.u8_at(8)} * 16, "tie packet control");
    const auto destinations = control.read<std::array<s32, 4>>(0);
    const auto sources = control.read<std::array<s32, 4>>(16);
    const auto strips = control.read_array<Strip>(0x2c, control.u8_at(0x23), "tie strips");
    const ByteView packed =
        blob.sub(start + control.size(), std::size_t{entry.u8_at(9)} * 16, "tie vertices");
    const std::size_t dinky = control.u8_at(0x28);  // the regular vertices' doublewords plus four

    if (dinky < 4 || dinky % 2 != 0) {
        fail("invalid tie vertex encoding");
    }

    auto stored = packed.read_array<Stored>(0, (dinky - 4) / 2, "tie regular vertices");
    const ByteView fat = packed.tail(stored.size() * sizeof(Stored), "tie extended vertices");

    // An odd count of the 24-byte extended vertices leaves 8 bytes of padding.
    if (fat.size() % 24 != 0 && fat.size() % 24 != 8) {
        fail("misaligned tie extended vertices");
    }

    for (std::size_t at = 0; at + 24 <= fat.size(); at += 24) {
        Stored v = fat.read<Stored>(at + 8);
        v.first = fat.u16_at(at + 6);
        stored.push_back(v);
    }

    if (stored.size() != entry.u8_at(10)) {
        fail("tie packet vertex count differs from its colour count");
    }

    std::map<u16, std::size_t> writes;

    for (std::size_t k = 0; k < stored.size(); ++k) {
        for (const u16 address : {stored[k].first, stored[k].second}) {
            if (address == 0) {
                continue;
            }

            const auto [it, added] = writes.emplace(address, k);

            if (!added && !stored[it->second].same_data(stored[k])) {
                fail("conflicting tie vertex writes");
            }
        }
    }

    const auto material = [&](s32 source) {
        if (source < 0 || source % s32{kAdGifSize} != 0
            || static_cast<std::size_t>(source) / kAdGifSize >= out.materials.size()) {
            fail("invalid tie material source");
        }

        return source / s32{kAdGifSize};
    };
    s32 address = 6, current = material(sources[0]);
    std::size_t shader = 1, strip = 0, expected = 0, winding = 0;
    std::vector<u32> primitive;
    const auto finish = [&] {
        if (primitive.size() != expected) {
            fail("tie strip vertex count mismatch");
        }

        for (std::size_t i = 2; i < primitive.size(); ++i) {
            const u32 a = primitive[i - 2], b = primitive[i - 1], c = primitive[i];
            MeshTriangle t;
            t.texture = current;
            t.vertices = i % 2 == winding ? std::array<u32, 3>{a, b, c} : std::array<u32, 3>{c, b, a};
            out.mesh.triangles.push_back(t);
        }

        primitive.clear();
        expected = 0;
    };

    while (!writes.empty() || strip < strips.size()) {
        const auto write =
            address <= 0xffff ? writes.find(static_cast<u16>(address)) : writes.end();

        if (strip < strips.size() && strips[strip].address == address) {
            finish();
            expected = strips[strip].count;
            winding = strips[strip].winding;

            if (expected < 3 || strips[strip].pad != 0 || winding > 1) {
                fail("unsupported tie strip descriptor");
            }

            ++strip;
            ++address;
        } else if (write != writes.end()) {
            if (strip == 0) {
                fail("tie vertex precedes its strip");
            }

            const Stored& v = stored[write->second];

            if (v.stq[2] != 4096) {
                fail("unsupported tie perspective texture coordinate");
            }

            const u32 colour = colour_base + static_cast<u32>(write->second);
            MeshVertex vertex;

            for (std::size_t k = 0; k < 3; ++k) {
                vertex.position[k] = v.position[k] * out.scale / 1024.0f;
            }

            vertex.uv = {v.stq[0] / 4096.0f, v.stq[1] / 4096.0f};

            if (colour < normals.size()) {
                vertex.normal = normals[colour];
            }

            primitive.push_back(static_cast<u32>(out.mesh.vertices.size()));
            out.mesh.vertices.push_back(vertex);
            out.colour.push_back(colour);
            writes.erase(write);
            address += 3;
        } else if (shader < 4 && destinations[shader - 1] == address) {
            finish();
            current = material(sources[shader]);
            ++shader;
            address += 6;
        } else {
            fail("missing GS event at {}", address);
        }
    }

    finish();
}

}  // namespace

TieClass parse_tie_class(ByteView blob) {
    TieClass out;
    out.scale = blob.f32_at(kScale);

    if (!std::isfinite(out.scale) || out.scale <= 0) {
        fail("invalid tie scale");
    }

    const std::size_t materials = blob.u8_at(kTextureCount);

    if (materials == 0 || materials > 16) {
        fail("invalid tie material count");
    }

    for (std::size_t i = 0; i < materials; ++i) {
        out.materials.push_back(
            material_of(blob.sub(blob.u32_at(kAdGifs) + i * kAdGifSize, kAdGifSize, "tie ad-gif"))
        );
    }

    std::vector<std::array<f32, 3>> normals;

    // A class whose remap does not read still has its geometry, without normals.
    try {
        normals = vertex_normals(blob);
    } catch (const AssetError&) {
        normals.clear();
    }

    const std::size_t table = blob.u32_at(kPackets);
    u32 colour_base = 0;

    for (std::size_t p = 0; p < blob.u8_at(kPacketCount); ++p) {
        try {
            read_packet(blob, table, p, colour_base, normals, out);
        } catch (const AssetError& error) {
            fail("packet {}: {}", p, error.what());
        }

        colour_base += blob.u8_at(table + p * 16 + 10);
    }

    return out;
}

TieLighting parse_tie_lighting(ByteView blob) {
    TieLighting out;
    out.normals = slot_normals(blob);

    for (const Refs& refs : vertex_refs(blob)) {
        out.vertices.insert(out.vertices.end(), refs.begin(), refs.end());
    }

    if ((blob.u16_at(kFlags) & 0x10) != 0) {
        out.flat = blob.u32_at(kFlatColour);
    }

    for (std::size_t i = 0; i < out.normals.size(); ++i) {
        for (std::size_t k = 0; k < 3; ++k) {
            out.positions.push_back(blob.s16_at(std::size_t{blob.u32_at(kNormals)} + 8 * i + 2 * k));
        }
    }

    return out;
}

std::vector<TieInstance> parse_tie_instances(ByteView gameplay) {
    const std::size_t at = gameplay.u32_at(0x34);

    if (at == 0) {
        return {};
    }

    const s32 count = gameplay.s32_at(at);

    if (count < 0 || count > 100'000) {
        fail("tie instances: implausible count {}", count);
    }

    return gameplay.read_array<TieInstance>(at + 0x10, static_cast<std::size_t>(count), "tie instances");
}

std::map<int, std::vector<u32>> parse_tie_slots(ByteView gameplay) {
    std::map<int, std::vector<u32>> out;
    std::size_t at = gameplay.u32_at(0x94);

    // An entry is {s16 instance, u16 n, n u16}, ended by a negative instance.
    while (at != 0 && at + 4 <= gameplay.size()) {
        const int instance = gameplay.s16_at(at);
        const std::size_t words = gameplay.u16_at(at + 2);

        if (instance < 0) {
            break;
        }

        const auto entry = gameplay.read_array<u16>(at + 4, words, "tie colours");
        at += 4 + 2 * words;

        if (words < 2) {
            continue;
        }

        // The base colour, and in its top byte how far the slots' 5:5:5:1 are shifted down.
        const u32 word = u32{entry[0]} | u32{entry[1]} << 16;
        const u32 base[] = {word & 0xff, word >> 8 & 0xff, word >> 16 & 0xff, 0x80};
        const u32 shift = std::min(word >> 24, 31u);
        auto& slots = out[instance];

        for (std::size_t i = 2; i < words; ++i) {
            const u32 h = entry[i];
            const u32 fields[] = {(h & 31) << 3, (h >> 5 & 31) << 3, (h >> 10 & 31) << 3, h >> 15 << 7};
            u32 colour = 0;

            for (std::size_t k = 0; k < 4; ++k) {
                colour |= std::min(255u, base[k] + (fields[k] >> shift)) << (8 * k);
            }

            slots.push_back(colour);
        }
    }

    return out;
}

}  // namespace openrac::assets::gc
