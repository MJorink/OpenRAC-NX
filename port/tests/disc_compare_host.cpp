// SPDX-License-Identifier: GPL-3.0-or-later
// Compare on-device conversion with a locally prepared PC export. No assets are bundled.
#include "polaris/features/scene/disc_cache.h"
#include "polaris/features/scene/switch_games.h"
#include "assets/disc/checksum.h"
#include <iostream>
#include <set>
#include <cmath>
#include <format>
#include <map>
using namespace openrac;
int main(int argc,char** argv) {
    if (argc != 4 && argc != 5) { std::cerr << "usage: native-compare GAME-ID NATIVE EXPORT [LEVEL]\n"; return 2; }
    const auto* game = scene::switch_game(argv[1]);
    if (!game) return 2;
    int errors = 0;
    for (int id : game->levels) {
        if (argc == 5 && id != std::stoi(argv[4])) continue;
        scene::LevelData a,b; std::string reason;
        auto folder = std::format("level_{:02}",id);
        if (!scene::load_level(std::filesystem::path(argv[2])/folder,a,reason) || !scene::load_level(std::filesystem::path(argv[3])/folder,b,reason)) { std::cerr << folder << ": " << reason << '\n'; ++errors; continue; }
        std::set<std::string> textures;
        std::vector<std::string> a_hash,b_hash;
        for (const auto& img : a.images) { auto hash = assets::disc::to_hex(assets::disc::sha256(img.pixels)); textures.insert(hash); a_hash.push_back(hash); }
        int missing = 0;
        for (const auto& img : b.images) { auto hash = assets::disc::to_hex(assets::disc::sha256(img.pixels)); if (!textures.contains(hash)) ++missing; b_hash.push_back(hash); }
        const auto materials = [](const scene::LevelData& scene,const std::vector<std::string>& hashes,unsigned model) {
            std::map<std::string,unsigned> counts;
            for (const auto& p : scene.models[model].primitives) {
                const auto& m = scene.materials[p.material];
                const auto key = std::format("{}/{}/{}/{}/{}/{}",m.image < 0 ? "none" : hashes[m.image],m.clamp_s,m.clamp_t,m.cutout,m.blend,m.metal);
                counts[key] += p.index_count;
            }
            return counts;
        };
        unsigned material_mismatches = 0;
        int classes = 0, triangles = 0, bounds = 0;
        for (const auto& [key,cls] : b.moby_classes) {
            if (cls.second) continue;
            auto found = a.moby_classes.find(key);
            if (found == a.moby_classes.end()) { ++classes; continue; }
            const auto& am = a.models[found->second.first]; const auto& bm = b.models[cls.first];
            if (materials(a,a_hash,found->second.first) != materials(b,b_hash,cls.first)) { ++material_mismatches; std::cerr << folder << " moby " << key << " material mismatch\n"; }
            unsigned ac = 0,bc = 0; for (const auto& p : am.primitives) ac += p.index_count; for (const auto& p : bm.primitives) bc += p.index_count;
            if (ac != bc) { ++triangles; std::cerr << folder << " moby " << key << " triangles " << ac/3 << " vs " << bc/3 << '\n'; }
            for (int k = 0; k < 3; ++k) if (std::abs(am.min[k]-bm.min[k]) > .001f || std::abs(am.max[k]-bm.max[k]) > .001f) { ++bounds; break; }
        }
        bool scenery = true;
        for (unsigned layer = 1; layer < 4; ++layer) {
            std::uint64_t ac = 0,bc = 0;
            std::map<std::string,std::uint64_t> at,bt;
            for (const auto& i : a.instances[layer]) for (const auto& p : a.models[i.model].primitives) ac += p.index_count;
            for (const auto& i : b.instances[layer]) for (const auto& p : b.models[i.model].primitives) bc += p.index_count;
            for (const auto& i : a.instances[layer]) for (const auto& [key,n] : materials(a,a_hash,i.model)) at[key] += n;
            for (const auto& i : b.instances[layer]) for (const auto& [key,n] : materials(b,b_hash,i.model)) bt[key] += n;
            if (at != bt) { ++material_mismatches; std::cerr << folder << " layer " << layer << " material mismatch\n"; }
            if (ac != bc) { scenery = false; std::cerr << folder << " layer " << layer << " triangles " << ac/3 << " vs " << bc/3 << '\n'; }
        }
        int extra = 0;
        for (const auto& [key,cls] : a.moby_classes) if (!b.moby_classes.contains(key) || b.moby_classes.at(key).second) { ++extra; std::cerr << folder << " moby " << key << " not in the export\n"; }
        // Going Commando: each tie and shrub in the export's order, its place, colours and what it is
        // lit again from, and the glow vertices and skins of its characters.
        int lights = 0;
        if (game->game == "rac2") {
            const auto differs = [&](const std::string& what) { if (++lights <= 5) std::cerr << folder << " " << what << " differ\n"; };
            for (unsigned layer = 2; layer < 4; ++layer) {
                const auto &as = a.instances[layer], &bs = b.instances[layer];
                if (as.size() != bs.size()) { differs(std::format("layer {} instances ({} vs {})",layer,as.size(),bs.size())); continue; }
                for (std::size_t n = 0; n < as.size(); ++n) {
                    float off = 0; for (int k = 0; k < 16; ++k) off = std::max(off,std::abs(as[n].matrix[k]-bs[n].matrix[k]));
                    if (off > 1e-3f) differs(std::format("layer {} instance {} matrices",layer,n));
                    if ((as[n].lights < 0) != (bs[n].lights < 0)) { differs(std::format("layer {} instance {} lit",layer,n)); continue; }
                    if (as[n].lights < 0) continue;
                    // As many as the mesh's vertices ask for.
                    int most = 0;
                    for (const auto& p : b.models[bs[n].model].primitives) for (unsigned v = 0; v < p.index_count; ++v) most = std::max(most,int(b.vertices[b.indices[p.first_index+v]].light_slot));
                    if (!std::equal(b.light_colours.begin()+bs[n].lights,b.light_colours.begin()+bs[n].lights+most+1,a.light_colours.begin()+as[n].lights)) differs(std::format("layer {} instance {} colours",layer,n));
                }
            }
            const auto corners = [](const scene::LevelData& l,unsigned model) {
                std::array<double,8> sum{};
                for (const auto& p : l.models[model].primitives) for (unsigned v = 0; v < p.index_count; ++v) {
                    const auto& x = l.vertices[l.indices[p.first_index+v]];
                    for (int k = 0; k < 3; ++k) { sum[k] += x.position[k]; sum[3] += x.weights[k]*(x.joints[k]+1); sum[6] += x.colour[k]; sum[7] += x.normal[k]; }
                    sum[4] += x.light_slot; sum[5] += x.uv[0]+x.uv[1];
                }
                return sum;
            };
            const auto same = [&](unsigned am,unsigned bm,const std::string& what) {
                const auto x = corners(a,am), y = corners(b,bm);
                for (int k = 0; k < 8; ++k) if (std::abs(x[k]-y[k]) > 1e-3*(1+std::abs(y[k])) + 0.05) { differs(std::format("{} sum {} ({} vs {})",what,k,x[k],y[k])); break; }
            };
            for (const auto& [key,cls] : b.moby_classes) if (!cls.second && a.moby_classes.contains(key)) same(a.moby_classes.at(key).first,cls.first,std::format("moby {} vertices",key));
            for (unsigned layer = 2; layer < 4; ++layer) if (a.instances[layer].size() == b.instances[layer].size()) {
                std::set<unsigned> seen;
                for (std::size_t n = 0; n < b.instances[layer].size(); ++n) if (seen.insert(b.instances[layer][n].model).second) same(a.instances[layer][n].model,b.instances[layer][n].model,b.models[b.instances[layer][n].model].name);
            }
            std::map<std::pair<int,int>,std::array<double,8>> af,bf;
            for (const auto& [l,f] : {std::pair{&a,&af},std::pair{&b,&bf}}) for (const auto& i : l->instances[1]) for (const auto& p : l->models[i.model].primitives) for (unsigned v = 0; v < p.index_count; ++v) {
                auto& sum = (*f)[{p.terrain_chunk,p.terrain_fragment}]; const auto& x = l->vertices[l->indices[p.first_index+v]];
                for (int k = 0; k < 3; ++k) { sum[k] += x.position[k]; sum[3+k] += x.colour[k]; } sum[6] += x.uv[0]; sum[7] += x.uv[1];
            }
            if (af.size() != bf.size()) differs(std::format("terrain fragments ({} vs {})",af.size(),bf.size()));
            for (const auto& [key,y] : bf) for (int k = 0; k < 8; ++k) if (!af.contains(key) || std::abs(af[key][k]-y[k]) > 1e-3*(1+std::abs(y[k])) + 0.05) { differs(std::format("terrain chunk {} fragment {} sum {}",key.first,key.second,k)); break; }
            if (a.light_sets != b.light_sets) differs("light sets");
            if (a.background != b.background) differs("backgrounds");
            if (a.tie_slots != b.tie_slots) differs("tie slots");
            if (a.tie_relight.size() != b.tie_relight.size()) differs("tie relighting counts");
            else for (std::size_t n = 0; n < b.tie_relight.size(); ++n) {
                const auto &x = a.tie_relight[n], &y = b.tie_relight[n];
                if ((x.cls < 0) != (y.cls < 0) || (y.cls >= 0 && (x.count != y.count || x.light_set != y.light_set))) { differs(std::format("tie {} relighting",n)); continue; }
                if (y.cls < 0) continue;
                const auto &p = a.tie_relight_classes[x.cls], &q = b.tie_relight_classes[y.cls];
                if (p.normals != q.normals || p.vertices != q.vertices || p.flat != q.flat || p.positions != q.positions || p.scale != q.scale) differs(std::format("tie {} relighting class",n));
            }
            if (a.shrub_relight.size() != b.shrub_relight.size() || a.shrub_billboards != b.shrub_billboards) differs("shrub relighting counts");
            else for (std::size_t n = 0; n < b.shrub_relight.size(); ++n) {
                const auto &x = a.shrub_relight[n], &y = b.shrub_relight[n];
                if ((x.cls < 0) != (y.cls < 0) || x.colour != y.colour || x.select != y.select || (y.cls >= 0 && a.shrub_relight_classes[x.cls] != b.shrub_relight_classes[y.cls])) differs(std::format("shrub {} relighting",n));
            }
            if ((a.variant_image < 0) != (b.variant_image < 0) || a.variant_images.size() != b.variant_images.size()) differs("paint job counts");
            else for (std::size_t n = 0; n < b.variant_images.size(); ++n) if (a_hash[a.variant_images[n]] != b_hash[b.variant_images[n]]) differs(std::format("paint job {}",n));
            // The bounds are not compared: the export's take in the mobys it places, which the game draws live.
            // The sky's shells: one model each here, one primitive or more of a single model in the export.
            const auto shells = [](const scene::LevelData& l) {
                std::map<int,std::uint64_t> counts;
                for (const auto& i : l.instances[0]) for (const auto& p : l.models[i.model].primitives) counts[p.shell] += p.index_count;
                return counts;
            };
            if (shells(a) != shells(b)) differs("sky shells");
        }
        std::cout << folder << ": missing textures=" << missing << " missing classes=" << classes << " class triangle mismatches=" << triangles << " class bounds mismatches=" << bounds << " material mismatches=" << material_mismatches << " scenery=" << scenery << " extra classes=" << extra << " other=" << lights << '\n';
        if (missing || classes || triangles || bounds || !scenery || material_mismatches || extra || lights) ++errors;
    }
    return errors ? 1 : 0;
}
