// SPDX-License-Identifier: GPL-3.0-or-later
// Native counterpart of editor/level.py and editor/port.py, using the shared
// format readers. No interpreter, GL context or copyrighted data is embedded.
#include "polaris/features/scene/disc_import.h"
#include "polaris/features/scene/disc_builder.h"
#include "assets/disc/frontend.h"
#include "assets/disc/transition.h"
#include "assets/disc/wad.h"
#include "assets/geometry/gadget.h"
#include "assets/geometry/sky.h"
#include "assets/geometry/tfrag.h"
#include "assets/geometry/tfrag_lighting.h"
#include "assets/geometry/tie_lighting.h"
#include "assets/geometry/shrub_lighting.h"
#include "assets/world/spaceships.h"
#include "assets/world/occlusion.h"
#include <map>
#include <cmath>
#include <limits>
#include <cstring>
namespace openrac::scene {
namespace {
using namespace disc_build;
struct Source {
    std::vector<u8> index, data, gs, gameplay;
    d::LevelCore core;
};
Source source(const d::Disc& disc, int id) {
    Source s;
    if (id == 99) {
        const auto range = d::global_sector_range(disc.toc(), 0x14e8);
        auto title = d::TitleWorld::parse(disc.iso().read_sectors(range.offset, range.size));
        s.index = std::move(title.index); s.data = std::move(title.data);
        s.gs = std::move(title.gs); s.gameplay = std::move(title.gameplay);
    } else if (id == 98) {
        const auto range = d::global_sector_range(disc.toc(), 0x13b8);
        flight_tables(decoded(disc.iso().read_sectors(range.offset, range.size)), s.index, s.data, s.gs);
        s.gameplay.resize(0x100);
    } else {
        auto files = disc.level(static_cast<u32>(id));
        if (!files.core_index || !files.core_data || !files.gs_ram || !files.gameplay_pal) fail("Level {} is missing required data", id);
        s.index = decoded(*files.core_index); s.data = decoded(*files.core_data);
        s.gs = decoded(*files.gs_ram); s.gameplay = decoded(*files.gameplay_pal);
    }
    s.core = d::parse_level_core(s.index, s.data.size());
    return s;
}
}
LevelData import_disc_level(const d::Disc& disc, int id, const r::NormalTable& normals, const SetupProgress& progress) {
    tick(progress, "Reading level data");
    auto s = source(disc,id); Builder b; b.l.level = id;
    const ByteView index(s.index), data(s.data), gs(s.gs), gameplay(s.gameplay);
    const auto tfrag = tex_table(index,0x30), moby = tex_table(index,0x38), tie = tex_table(index,0x40), shrub = tex_table(index,0x48);
    const auto mobys = classes(index,0x18), ties = classes(index,0x20);
    const auto shrubs = r::read_core_table<r::CoreShrubClassEntry>(index,index.read<s32>(0x28,"shrub count"),index.read<s32>(0x2c,"shrub offset"),"shrubs");
    const auto textures_at = index.read<s32>(0x60,"texture data");
    for (auto& t : r::decode_level_textures({tfrag,moby,tie,shrub,shrubs},data.tail(textures_at,"texture data"),gs)) {
        b.image(std::move(t.image),static_cast<int>(t.table),static_cast<int>(t.index));
    }
    for (const auto [at,palette,key] : {std::array<int,3>{0x90,0x94,-2},std::array<int,3>{0x98,0x9c,-3}}) {
        const int pixels = index.read<s32>(at,"metal pixels"), clut = index.read<s32>(palette,"metal palette");
        const int side = key == -2 ? 128 : 64;
        if (pixels > 0 && std::size_t(pixels) + side*side <= gs.size() && clut >= 0 && std::size_t(clut)+1024 <= gs.size())
            b.image(decode_indexed8(gs.sub(pixels,side*side,"metal image"),side,side,gs.sub(clut,1024,"metal palette")),5,key);
    }
    b.grey();
    const auto lights = r::parse_light_bank(gameplay);
    const auto tie_instances = r::parse_tie_instances(gameplay);
    const auto shrub_instances = r::parse_shrub_instances(gameplay);
    std::optional<assets::OcclusionMappings> visibility;
    if (auto grid = s.core.block(data,"occlusion")) {
        const auto at = gameplay.read<u32>(0x8c,"visibility mappings");
        if (at) { visibility = assets::read_occlusion_mappings(Game::Rac1,gameplay.tail(at,"visibility mappings")); b.l.pvs.grid = grid->to_vector(); }
    }
    assets::LevelOcclusion occlusion;
    if (visibility) {
        std::vector<s32> keys;
        for (const auto& i : tie_instances) keys.push_back(i.occlusion_index);
        assets::resolve_tie_occlusion(*visibility,keys,occlusion);
    }
    for (const auto& set : lights.sets) for (const auto& v : {set.color_a,set.dir_a,set.color_b,set.dir_b}) b.l.light_sets.insert(b.l.light_sets.end(),v.begin(),v.end());
    if (auto sky_bytes = s.core.block(data,"sky")) {
        tick(progress,"Decoding sky");
        auto sky = r::parse_sky(*sky_bytes);
        for (auto& t : r::decode_sky_textures(*sky_bytes,sky)) b.image(std::move(t.image),6,static_cast<int>(t.index));
        for (std::size_t n = 0; n < sky.shells.size(); ++n) {
            auto model = b.mesh(r::sky_shell_mesh(sky.shells[n]),std::format("Sky_{}",n),[&](int t) { return b.material(6,t,3,false,true); },{},{},1,static_cast<int>(n));
            b.l.instances[0].push_back({model});
        }
        for (int k = 0; k < 3; ++k) b.l.background[k] = sky.header.colour[k] / 255.0f;
    }
    if (id != 98) if (auto terrain = s.core.block(data,"tfrags")) {
        auto frags = r::parse_tfrags(*terrain);
        if (visibility) {
            std::vector<u8> keys;
            for (const auto& f : frags) keys.push_back(f.header.tri_count);
            assets::resolve_tfrag_occlusion(*visibility,keys,occlusion);
        }
        for (std::size_t n = 0; n < frags.size(); ++n) {
            tick(progress,"Decoding and lighting terrain");
            frags[n].rgba = r::light_tfrag(frags[n],lights,normals);
            auto mesh = r::tfrag_mesh(frags[n],0);
            const auto triangles = r::tfrag_triangles(frags[n],0);
            for (std::size_t t = 0; t < triangles.size(); ++t) mesh.triangles[t].texture = triangles[t].ad_gif;
            auto model = b.mesh(mesh,std::format("Tfrag_{}",n),[&](int t) {
                const auto& gif = frags[n].ad_gifs.at(t);
                return b.material(0,static_cast<int>(gif.texture_index()),clamp_axes(gif.clamp));
            },{},{},1,-1,static_cast<int>(n));
            Instance placed; placed.model = model;
            if (n < occlusion.tfrag.size()) {
                placed.occlusion = occlusion.tfrag[n].word;
                for (auto& p : b.l.models[model].primitives) p.occlusion = placed.occlusion;
            }
            b.l.instances[1].push_back(placed);
        }
    }
    for (auto& item : r::parse_level_tie_classes(ties,data)) {
        tick(progress,"Decoding and lighting props");
        std::vector<float> slots;
        for (const auto& p : item.tie.lods[0]) for (const auto& v : p.vertices) slots.push_back(v.color);
        auto model = b.mesh(r::tie_mesh(item.tie,0),std::format("tie_{}",item.entry.o_class),[&](int slot) {
            const int wrap = slot >= 0 && std::size_t(slot) < item.tie.ad_gifs.size() ? clamp_axes(item.tie.ad_gifs[slot].clamp) : 0;
            return b.material(2,item.entry.texture_table_index(slot),wrap);
        },slots);
        for (std::size_t n = 0; n < tie_instances.size(); ++n) if (const auto& i = tie_instances[n]; i.o_class == item.entry.o_class) {
            Instance placed; placed.model = model; const auto m = r::instance_world_matrix(i.matrix); std::memcpy(placed.matrix.data(),m.data(),64);
            placed.lights = static_cast<int>(b.l.light_colours.size());
            if (n < occlusion.tie.size()) placed.occlusion = occlusion.tie[n].word;
            for (const auto& c : r::light_tie_instance(item.tie,i,lights)) { u32 packed; std::memcpy(&packed,c.data(),4); b.l.light_colours.push_back(packed); }
            b.l.instances[2].push_back(placed); b.l.draw_distances[2].push_back(std::min(float(i.draw_distance),720.0f));
        }
    }
    for (auto& item : r::parse_level_shrub_classes(shrubs,data)) {
        tick(progress,"Decoding and lighting shrubs");
        const auto model = shrub_model(b, item.entry, item.shrub);
        for (const auto& i : shrub_instances) if (i.o_class == item.entry.base.o_class) {
            Instance placed; placed.model = model; const auto m = r::instance_world_matrix(i.matrix); std::memcpy(placed.matrix.data(),m.data(),64);
            placed.lights = static_cast<int>(b.l.light_colours.size());
            for (const auto& c : r::light_shrub_instance(item.shrub,i,lights)) { u32 packed; std::memcpy(&packed,c.data(),4); b.l.light_colours.push_back(packed); }
            b.l.instances[3].push_back(placed);
            float distance = std::max(16.0f,i.draw_distance);
            if (item.shrub.billboard) distance = std::max(distance,float(static_cast<int>(item.shrub.billboard->fade_distance) & 255) + 24);
            b.l.draw_distances[3].push_back(std::min(distance,500.0f));
        }
    }
    for (const auto& item : r::parse_level_moby_classes(mobys,data)) { tick(progress,"Decoding characters and objects"); b.moby(item.entry,item.moby); }
    const auto gadgets = r::read_core_table<r::CoreGadgetEntry>(index,index.read<s32>(0x80,"gadget count"),index.read<s32>(0x84,"gadget table"),"gadgets");
    for (const auto& item : r::parse_gadget_classes(gadgets,mobys,data)) { tick(progress,"Decoding weapons and gadgets"); b.moby(item.moby.entry,item.moby.moby); }
    for (unsigned k = 0; k < 3; ++k) {
        tick(progress,"Decoding ships");
        const auto range = d::global_sector_range(disc.toc(),0x12c8 + (k+1)*8);
        const auto bytes = decoded(disc.iso().read_sectors(range.offset,range.size));
        const auto ship = assets::read_spaceship_file(Game::Rac1,bytes);
        for (int extra = 0; extra < 2; ++extra) {
            const int texture = 1000 + int(k)*2 + extra;
            b.image((extra ? ship.extra_texture : ship.ship_texture).image().decode(),1,texture);
            auto c = r::parse_moby_class(extra ? ship.extra_class : ship.ship_class);
            r::CoreClassEntry entry; entry.o_class = extra ? assets::kRac1ShipExtraClasses[k] : assets::kRac1ShipClasses[k];
            // These keys exceed the disc's u8 slots; bind their one image directly.
            auto high = r::moby_mesh(c,c.high_lod);
            auto model = b.mesh(high.mesh,std::format("ship_{}",entry.o_class),[&](int) { return b.material(1,texture,false); },{},
                c.skeleton.matrices.empty() ? std::vector<r::MobySkin>{} : high.skins,1/c.header.scale);
            b.l.moby_classes[entry.o_class] = {model,false};
        }
    }
    scenery_bounds(b.l);
    return std::move(b.l);
}
}
