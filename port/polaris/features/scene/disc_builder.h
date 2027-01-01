// SPDX-License-Identifier: GPL-3.0-or-later
// What the native disc importers share (disc_import.cpp, disc_import_rac2.cpp): a LevelData being
// built out of the format readers' textures and meshes.
#pragma once
#include "assets/disc/wad.h"
#include "assets/geometry/gs_adgif.h"
#include "assets/geometry/moby.h"
#include "assets/geometry/shrub.h"
#include "assets/geometry/texture.h"
#include "polaris/features/scene/disc_import.h"
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <stdexcept>
namespace openrac::scene::disc_build {
using namespace assets;
namespace d = assets::disc;
namespace r = assets::rac1;
inline std::vector<u8> decoded(ByteView b) { return d::is_wad(b) ? d::wad_decompress(b) : b.to_vector(); }
inline void tick(const SetupProgress& cb, std::string text) { if (cb && !cb(text, 0, 0)) throw std::runtime_error("Setup cancelled; completed levels are kept"); }
using TextureKey = std::pair<int,int>;
// The texture groups are the exporter's: 0 terrain, 1 mobys, 2 ties, 3 shrubs, 5 the metal maps
// (-2 chrome, -3 glass), 6 the sky, 7 the ship's paint jobs. (1, -1) is the untextured grey.
struct Builder {
    LevelData l;
    std::map<TextureKey,int> textures;
    void grey() {
        RgbaImage g; g.width = g.height = 8; g.rgba.resize(8*8*4,128);
        for (unsigned i = 3; i < g.rgba.size(); i += 4) g.rgba[i] = 255;
        image(std::move(g),1,-1);
    }
    int image(RgbaImage img, int group, int index) {
        renderer::Rgba8Image out;
        out.width = static_cast<int>(img.width); out.height = static_cast<int>(img.height); out.pixels = std::move(img.rgba);
        bool alpha = false;
        for (std::size_t n = 3; n < out.pixels.size(); n += 4) if (out.pixels[n] < 250) { alpha = true; break; }
        int id = static_cast<int>(l.images.size());
        l.images.push_back(std::move(out)); l.translucent_images.push_back(alpha);
        l.image_paths.push_back(std::format("native/{}/{}", group, index)); textures[{group,index}] = id;
        return id;
    }
    int material(int group, int texture, int clamp, bool metal = false, bool blend = false, bool opaque = false) {
        Material m;
        auto it = textures.find({group,texture});
        if (it != textures.end()) m.image = it->second;
        m.metal = metal; m.clamp_s = (clamp & 1) != 0; m.clamp_t = (clamp & 2) != 0;
        m.blend = blend; m.cutout = !blend && !metal && !opaque && m.image >= 0 && l.translucent_images[m.image];
        for (std::size_t i = 0; i < l.materials.size(); ++i) {
            const auto& a = l.materials[i];
            if (a.image == m.image && a.metal == m.metal && a.cutout == m.cutout && a.blend == m.blend && a.clamp_s == m.clamp_s && a.clamp_t == m.clamp_t) return static_cast<int>(i);
        }
        l.materials.push_back(m); return static_cast<int>(l.materials.size() - 1);
    }
    unsigned mesh(const Mesh& mesh, const std::string& name, const std::function<int(int)>& mat,
        const std::vector<float>& slots = {}, const std::vector<r::MobySkin>& skins = {}, float scale = 1,
        int shell = -1, int fragment = -1) {
        Model model; model.name = name;
        const auto base = static_cast<unsigned>(l.vertices.size());
        bool first = true;
        for (std::size_t n = 0; n < mesh.vertices.size(); ++n) {
            const auto& a = mesh.vertices[n]; Vertex v{};
            for (int k = 0; k < 3; ++k) { v.position[k] = a.position[k] * scale; v.normal[k] = a.normal[k]; }
            std::copy(a.uv.begin(), a.uv.end(), v.uv);
            for (int k = 0; k < 4; ++k) v.colour[k] = a.rgba[k] / 128.0f;
            v.light_slot = n < slots.size() ? slots[n] : -1;
            if (n < skins.size()) for (unsigned k = 0; k < skins[n].count; ++k) {
                v.joints[k] = skins[n].joints[k]; v.weights[k] = skins[n].weights[k] / 256.0f;
                model.joints = std::max(model.joints, int(v.joints[k]) + 1);
            }
            for (int k = 0; k < 3; ++k) {
                model.min[k] = first ? v.position[k] : std::min(model.min[k], v.position[k]);
                model.max[k] = first ? v.position[k] : std::max(model.max[k], v.position[k]);
            }
            first = false; l.vertices.push_back(v);
        }
        // Preserve triangle order within a material, as the GLB export does.
        std::map<int,std::vector<u32>> grouped;
        for (const auto& t : mesh.triangles) for (auto v : t.vertices) {
            if (v >= mesh.vertices.size()) fail("{}: invalid mesh index", name);
            grouped[mat(t.texture)].push_back(base + v);
        }
        for (const auto& [material, indices] : grouped) {
            Primitive p; p.material = material; p.first_index = static_cast<u32>(l.indices.size());
            p.index_count = static_cast<u32>(indices.size()); p.shell = shell; p.terrain_fragment = fragment;
            l.indices.insert(l.indices.end(), indices.begin(), indices.end()); model.primitives.push_back(p);
        }
        l.models.push_back(std::move(model)); return static_cast<unsigned>(l.models.size() - 1);
    }
    void moby(const r::CoreClassEntry& entry, const r::MobyClass& c) {
        if (l.moby_classes.contains(entry.o_class) || c.high_lod.empty()) return;
        moby_model(entry.o_class, c, [&](int slot) { return material(1, entry.texture_table_index(slot), false); },
            [&](int map) { return material(5,map,false,true); }, true);
    }
    // A moby class's model, skinned when it has a skeleton, its packets' faces in the materials of their
    // texture slots and its metal packets' in those of the maps they name.
    void moby_model(int o_class, const r::MobyClass& c, const std::function<int(int)>& material_for,
        const std::function<int(int)>& metal_for, bool glow_packets) {
        if (!(c.header.scale > 0) || !std::isfinite(c.header.scale)) fail("Invalid scale for moby {}", o_class);
        auto high = r::moby_mesh(c, c.high_lod);
        std::vector<float> slots;
        for (std::size_t p = 0; p < c.high_lod.size(); ++p) {
            // RAC1 has whole glow packets (glow_packets); a later game's packets end in glow vertices.
            const std::size_t count = c.high_lod[p].vertices.size(), tail = c.high_lod[p].glow_tail;
            for (std::size_t n = 0; n < count; ++n)
                slots.push_back((glow_packets ? p >= c.header.glow_high : n + tail >= count) ? -2.0f : -1.0f);
        }
        const auto skins = c.skeleton.matrices.empty() ? std::vector<r::MobySkin>{} : high.skins;
        auto model = mesh(high.mesh, std::format("moby_{}", o_class), material_for, slots, skins, 1 / c.header.scale);
        if (!c.metal.empty()) {
            auto metal = r::moby_mesh(c, c.metal);
            auto shine = mesh(metal.mesh, "metal", metal_for, {},
                c.skeleton.matrices.empty() ? std::vector<r::MobySkin>{} : metal.skins, 1 / c.header.scale);
            auto& dst = l.models[model]; auto& src = l.models[shine];
            dst.primitives.insert(dst.primitives.end(), src.primitives.begin(), src.primitives.end());
            dst.joints = std::max(dst.joints, src.joints);
            l.models.pop_back();
        }
        l.moby_classes[o_class] = {model,false};
    }
};
inline std::vector<r::CoreClassEntry> classes(ByteView index, int at) {
    return r::read_core_table<r::CoreClassEntry>(index, index.read<s32>(at,"class count"), index.read<s32>(at+4,"class offset"), "classes");
}
inline std::vector<r::CoreTextureEntry> tex_table(ByteView index, int at) {
    return r::read_core_table<r::CoreTextureEntry>(index, index.read<s32>(at,"texture count"), index.read<s32>(at+4,"texture offset"), "textures");
}
// The axes an A+D quadword clamps the texture on (bit 0 S, bit 1 T), when it is CLAMP_1's.
inline int clamp_axes(const AdGif& reg) {
    return reg.address == 0x08 ? int((reg.data_lo & 3) == 1) | (int((reg.data_hi & 3) == 1) << 1) : 0;
}
// A flight's lump (a small level core whose header lists the tables in another order) as a level's
// core index, core data and GS RAM.
inline void flight_tables(const std::vector<u8>& bytes, std::vector<u8>& index, std::vector<u8>& data, std::vector<u8>& gs) {
    ByteView lump(bytes);
    const auto h = [&](std::size_t i) { return lump.read<s32>(i * 4, "flight header"); };
    const int base = h(1);
    lump.check(0, base, "flight data base");
    index.resize(0x100 + base);
    std::memcpy(index.data() + 0x100, bytes.data(), base);
    const auto put = [&](int at, s32 value) { std::memcpy(index.data() + at, &value, 4); };
    const auto table = [&](int at, int n, int off) { put(at, h(n)); put(at + 4, h(off) + 0x100); };
    table(0,2,3); put(0x10,h(0x12)); table(0x18,4,5); table(0x38,6,7);
    put(0x60,h(0xc)); put(0x90,h(0x10)); put(0x94,h(0x11));
    data = lump.tail(base, "flight core").to_vector(); put(0x8c, static_cast<s32>(data.size()));
    gs = lump.sub(h(0), base - h(0), "flight GS").to_vector();
}
// A shrub class's model.
inline unsigned shrub_model(Builder& b, const r::CoreShrubClassEntry& entry, const r::ShrubClass& shrub) {
    std::vector<float> slots;
    for (const auto& p : shrub.packets) for (const auto& v : p.vertices) slots.push_back(v.normal);
    auto mesh = r::shrub_mesh(shrub);
    std::size_t face = 0;
    for (const auto& packet : shrub.packets) for (const auto& triangle : r::shrub_triangles(packet)) {
        int wrap = 0;
        for (const auto& gif : packet.ad_gifs) if (gif.tex0.data_lo == triangle.texture) { wrap = clamp_axes(gif.clamp); break; }
        mesh.triangles.at(face++).texture = triangle.texture | (wrap << 16);
    }
    // Match the PC exporter: strip-join faces have zero area, and the
    // remaining faces wind toward the summed vertex normals.
    std::vector<MeshTriangle> drawn;
    for (auto triangle : mesh.triangles) {
        const auto& a = mesh.vertices[triangle.vertices[0]];
        const auto& c = mesh.vertices[triangle.vertices[2]];
        const auto& v = mesh.vertices[triangle.vertices[1]];
        std::array<double,3> ab,ac,cross;
        for (int k = 0; k < 3; ++k) { ab[k] = double(v.position[k])-a.position[k]; ac[k] = double(c.position[k])-a.position[k]; }
        cross = {ab[1]*ac[2]-ab[2]*ac[1],ab[2]*ac[0]-ab[0]*ac[2],ab[0]*ac[1]-ab[1]*ac[0]};
        double area = 0, facing = 0;
        for (int k = 0; k < 3; ++k) { area += cross[k]*cross[k]; facing += cross[k]*(a.normal[k]+v.normal[k]+c.normal[k]); }
        if (area < 1e-24) continue;
        if (facing < 0) std::swap(triangle.vertices[0],triangle.vertices[2]);
        drawn.push_back(triangle);
    }
    mesh.triangles = std::move(drawn);
    return b.mesh(mesh,std::format("shrub_{}",entry.base.o_class),[&](int t) { return b.material(3,entry.base.texture_table_index(t & 0xffff),t >> 16); },slots);
}
// The bounds of everything placed but the sky.
inline void scenery_bounds(LevelData& l) {
    bool first = true;
    for (unsigned layer = 1; layer < 4; ++layer) for (const auto& i : l.instances[layer]) {
        const auto& model = l.models[i.model];
        for (unsigned corner = 0; corner < 8; ++corner) {
            renderer::Vec3 p; for (int k = 0; k < 3; ++k) p[k] = corner & (1u << k) ? model.max[k] : model.min[k];
            p = renderer::transform_point(i.matrix,p);
            for (int k = 0; k < 3; ++k) { l.bounds_min[k] = first ? p[k] : std::min(l.bounds_min[k],p[k]); l.bounds_max[k] = first ? p[k] : std::max(l.bounds_max[k],p[k]); }
            first = false;
        }
    }
}
}
