// SPDX-License-Identifier: GPL-3.0-or-later
// Going Commando's levels from its disc, as load_level gives the PC export's (extractor/port.py):
// the native counterpart of extractor/level.py's load_wad_level and load_wad_flight and of
// extractor/moby_class.py's moby_classes, which say where each fact comes from. As there, what does
// not decode in a class or fragment is left out with its instances, never the level.
#include "polaris/features/scene/disc_import.h"
#include "polaris/features/scene/disc_builder.h"
#include "assets/geometry/gc_tie.h"
#include "assets/geometry/sky.h"
#include "assets/geometry/tfrag.h"
#include "assets/geometry/tfrag_lighting.h"
#include "assets/geometry/shrub_lighting.h"
#include <set>
namespace openrac::scene {
namespace {
using namespace disc_build;
namespace gc = assets::gc;

// The numbers of the textures that are not a level's own, among the mobys' (group 1), and the
// classes the port draws his other looks, wrenches and hulls and the bangles by (rac2/profile.cpp).
constexpr int kHeroTextures = 1000, kLookTextures = 16, kMoreLookTextures = 2000,
              kItemTextures = 1200, kShipTexture = 1300;
constexpr int kWrenchClass = 71, kShipClass = 3412, kLookClasses = 6000, kWrenchClasses = 6020,
              kHullClasses = 6030, kBangleClasses = 100000, kBangles = 15;
constexpr int kFirstFlight = 98;  // the flights are levels 98 down

struct Source {
    std::vector<u8> index, data, gs, gameplay;
    std::vector<std::pair<int, std::vector<u8>>> chunks;  // the streamed chunks' terrain
    bool flight = false;
};

Source source(const d::GcDisc& disc, int id) {
    Source s;
    if (id <= kFirstFlight && id > kFirstFlight - d::GcDisc::kFlights) {
        s.flight = true;
        flight_tables(decoded(disc.flight(kFirstFlight - id)), s.index, s.data, s.gs);
        s.gameplay.resize(0x100);
        return s;
    }
    const auto level = std::find_if(disc.levels().begin(), disc.levels().end(), [&](const auto& l) { return l.id == id; });
    if (level == disc.levels().end()) fail("Level {} is not on the disc", id);
    {
        const auto bytes = disc.read(*level, level->data);
        const ByteView data(bytes);
        // The level data starts with its parts' (offset, size): 1 the core index, 2 the GS RAM
        // lump, 9 the core data.
        const auto part = [&](std::size_t n, const char* what) {
            const s32 at = data.s32_at(n * 8), size = data.s32_at(n * 8 + 4);
            if (at <= 0 || size <= 0) fail("Level {} has no {}", id, what);
            return decoded(data.sub(at, size, what));
        };
        s.index = part(1, "core index"); s.gs = part(2, "GS RAM"); s.data = part(9, "core data");
    }
    s.gameplay = decoded(disc.read(*level, level->gameplay));
    for (std::size_t n = 1; n < level->chunks.size(); ++n) if (level->chunks[n].present()) {
        const auto bytes = disc.read(*level, level->chunks[n]);
        const ByteView chunk(bytes);
        if (const s32 at = chunk.s32_at(0); at > 0) s.chunks.push_back({int(n), decoded(chunk.tail(at, "chunk terrain"))});
    }
    return s;
}

// A texture record (his packs', the items' and his ship's): sizes, CLUT, 8-bit pixels.
RgbaImage record_texture(ByteView data, std::size_t at) {
    const s32 width = data.s32_at(at + 8), height = data.s32_at(at + 12);
    if (width <= 0 || height <= 0 || width > 1024 || height > 1024) fail("texture record of {} x {}", width, height);
    return decode_indexed8(data.sub(at + 0x420, std::size_t(width) * height, "texture pixels"), width, height,
        data.sub(at + 0x20, 1024, "texture palette"));
}

// A pack's textures: a count, then the offset of each record.
std::vector<RgbaImage> pack_textures(ByteView data) {
    std::vector<RgbaImage> out;
    const s32 count = data.s32_at(0);
    if (count < 0 || count > 16) fail("texture pack of {} textures", count);
    for (s32 n = 0; n < count; ++n) out.push_back(record_texture(data, data.u32_at(4 + n * 4)));
    return out;
}

int look_texture(int look, int n) {
    const int at = kHeroTextures + look * kLookTextures;
    return (at + kLookTextures <= kItemTextures ? at : kMoreLookTextures + look * kLookTextures) + n;
}

// The level's own textures, and the chrome and glass maps.
void level_textures(Builder& b, ByteView index, ByteView data, ByteView gs, const std::vector<r::CoreClassEntry>& mobys) {
    const std::size_t pixels = index.u32_at(0x60);
    // The GS RAM table goes on past its count with the stashed textures' blocks: the pixels of the
    // classes listed at +0xac are in the GS RAM lump, from the first such block's address.
    const std::size_t uploads = index.u32_at(0), upload_table = index.u32_at(4);
    std::set<int> stashed;
    std::size_t stash = 0;
    if (index.s32_at(0x84) > 0) {
        stash = index.u32_at(upload_table + uploads * 16 + 8);
        std::set<int> of;
        for (std::size_t at = index.u32_at(0xac); index.s16_at(at) >= 0; at += 2) of.insert(index.s16_at(at));
        for (const auto& entry : mobys) if (of.contains(entry.o_class))
            for (const u8 slot : entry.textures) if (slot != 0xff) stashed.insert(slot);
    }
    for (int group = 0; group < 4; ++group) {
        const auto table = tex_table(index, 0x30 + group * 8);
        for (std::size_t n = 0; n < table.size(); ++n) {
            const auto record = index.sub(index.u32_at(0x34 + group * 8) + n * 16, 16, "texture entry");
            const std::size_t at = record.u32_at(0), width = record.u16_at(4), height = record.u16_at(6), palette = record.u16_at(10);
            if (!width && !height) continue;
            const bool in_stash = group == 1 && stashed.contains(static_cast<int>(n));
            const auto texels = in_stash ? gs.sub(stash + at, width * height, "stashed texture")
                                         : data.sub(pixels + at, width * height, "texture");
            b.image(decode_indexed8(texels, u32(width), u32(height), gs.sub(palette * 256, 1024, "palette")), group, int(n));
        }
    }
    // A level's maps start the stash; a flight has none, and its chrome map's own place in the lump.
    for (const auto [at, side, key] : {std::array<int,3>{0x90,128,-2}, std::array<int,3>{0x98,64,-3}}) {
        const std::size_t map = stash + index.u32_at(at), palette = index.u32_at(at + 4);
        if (map != 0 && map + side * side <= gs.size() && palette + 1024 <= gs.size())
            b.image(decode_indexed8(gs.sub(map, side * side, "metal map"), side, side, gs.sub(palette, 1024, "metal palette")), 5, key);
    }
}

// The moby classes, by their numbers.
struct Mobys {
    Builder& b;
    using Remap = std::function<int(int)>;  // a class's texture slot to a moby texture's number, -1 none

    // Whether the class decodes whole, as the exporter decides it, so that a level has the same ones.
    static void check(const r::MobyClass& c) {
        const int joints = std::max<int>(c.header.joint_count, 1);
        bool drawn = false;
        for (const auto* list : {&c.high_lod, &c.metal}) for (const auto& packet : *list) {
            if (packet.unresolved_duplicates) fail("a vertex copies an empty cache slot");
            for (const auto& t : packet.triangles) {
                if (packet.is_metal ? t.texture != -2 && t.texture != -3 : t.texture < -1 || t.texture >= 16)
                    fail("a face uses texture {}", t.texture);
                drawn = drawn || !packet.is_metal;
            }
            if (!packet.is_metal) for (const auto& v : packet.vertices)
                for (int k = 0; k < v.skin.count; ++k) if (v.skin.joints[k] >= joints) fail("a vertex uses joint {} of {}", v.skin.joints[k], joints);
        }
        if (!drawn) fail("no drawn triangles");
    }

    void add(int id, ByteView blob, const Remap& remap, std::optional<ByteView> mesh_file = {},
        std::optional<std::array<std::size_t,2>> packets = {}) {
        const auto old = b.l.moby_classes.find(id);
        try {
            r::MobyReadOptions options;
            options.compact = blob.u8_at(0xb) == 0;
            options.mesh_file = mesh_file; options.packets = packets; options.low_lod = false;
            auto c = r::parse_moby_class(blob, options);
            if (c.high_lod.empty()) { if (old != b.l.moby_classes.end()) b.l.moby_classes.erase(old); return; }
            check(c);
            if (c.skeleton.trans.empty()) c.skeleton.matrices.clear();  // both, or a mesh at rest
            b.moby_model(id, c, [&](int slot) {
                const int texture = slot < 0 ? -1 : remap(slot);
                return b.textures.contains({1,texture}) ? b.material(1,texture,0) : b.material(1,-1,0);
            }, [&](int map) {
                return b.textures.contains({5,map}) ? b.material(5,map,0,true) : b.material(1,-1,0,true);
            }, false);
        } catch (const AssetError&) {
            if (old != b.l.moby_classes.end()) b.l.moby_classes.erase(id);
        }
    }

    // The parts of the class past its LOD lists that a moby draws by the bits of its bangle word,
    // as classes of their own: the broken crates' and destroyed enemies' pieces.
    void bangles(int id, ByteView blob, const Remap& remap) {
        const std::size_t at = std::size_t(blob.u8_at(0x2c)) * 16;
        if (!at || at + 4 + kBangles * 4 > blob.size()) return;
        for (int n = 0; n < kBangles; ++n) {
            const std::size_t first = blob.u8_at(at + 4 + n * 4), count = blob.u8_at(at + 5 + n * 4);
            if (count) add(kBangleClasses + id * 16 + n, blob, remap, {}, std::array{first, count});
        }
    }
};
}  // namespace

LevelData import_rac2_level(const d::GcDisc& disc, int id, const r::NormalTable& normals, const SetupProgress& progress) {
    tick(progress, "Reading level data");
    const auto s = source(disc, id);
    Builder b; b.l.level = id; b.l.game = "rac2";
    const ByteView index(s.index), data(s.data), gs(s.gs), gameplay(s.gameplay);
    const auto mobys = classes(index, 0x18), ties = classes(index, 0x20);
    const auto shrubs = r::read_core_table<r::CoreShrubClassEntry>(index, index.s32_at(0x28), index.s32_at(0x2c), "shrubs");
    level_textures(b, index, data, gs, mobys);
    b.grey();
    const auto lights = r::parse_light_bank(gameplay);
    for (const auto& set : lights.sets) for (const auto& v : {set.color_a,set.dir_a,set.color_b,set.dir_b}) b.l.light_sets.insert(b.l.light_sets.end(),v.begin(),v.end());

    // The core's blocks are read from their starts, each by its own counts and offsets: RAC1's rule for
    // where one ends (parse_level_core) takes words of this index for starts that are not.
    if (const s32 at = index.s32_at(0x10); at > 0) {
        tick(progress, "Decoding sky");
        const auto sky_bytes = data.tail(at, "sky");
        auto sky = r::parse_sky(sky_bytes);
        for (auto& t : r::decode_sky_textures(sky_bytes, sky)) b.image(std::move(t.image), 6, static_cast<int>(t.index));
        for (std::size_t n = 0; n < sky.shells.size(); ++n) {
            auto model = b.mesh(r::sky_shell_mesh(sky.shells[n]), std::format("Sky_{}",n), [&](int t) { return b.material(6,t,3,false,true); }, {}, {}, 1, static_cast<int>(n));
            b.l.instances[0].push_back({model});
        }
        for (int k = 0; k < 3; ++k) b.l.background[k] = sky.header.colour[k] / 255.0f;
    }

    const auto terrain = [&](ByteView block, int chunk) {
        auto frags = r::parse_tfrags(block);
        for (std::size_t n = 0; n < frags.size(); ++n) {
            tick(progress, "Decoding and lighting terrain");
            frags[n].rgba = r::light_tfrag(frags[n], lights, normals);
            auto mesh = r::tfrag_mesh(frags[n], 0);
            // Negative coordinates are at half scale, as extractor/terrain.py reads them: only so
            // do neighbouring faces' pictures meet.
            for (auto& v : mesh.vertices) for (auto& c : v.uv) if (c < 0) c /= 2;
            const auto triangles = r::tfrag_triangles(frags[n], 0);
            for (std::size_t t = 0; t < triangles.size(); ++t) mesh.triangles[t].texture = triangles[t].ad_gif;
            const auto model = b.mesh(mesh, std::format("Tfrag_{}_{}",chunk,n), [&](int t) {
                const auto& gif = frags[n].ad_gifs.at(t);
                return b.material(0, static_cast<int>(gif.texture_index()), clamp_axes(gif.clamp));
            }, {}, {}, 1, -1, static_cast<int>(n));
            for (auto& p : b.l.models[model].primitives) p.terrain_chunk = chunk;
            b.l.instances[1].push_back({model});
        }
    };
    if (!s.flight) {
        terrain(data.tail(index.u32_at(0x08), "terrain"), 0);
        for (const auto& [chunk, block] : s.chunks) terrain(block, chunk);
    }

    // The ties: a class's mesh, then the instances in the gameplay file's order, each lit as the
    // game's PatchTieVertexLighting lights it at load, with what it is lit from kept beside it for
    // the ties the game moves.
    struct Tie { unsigned model = 0; std::optional<int> lighting; };
    std::map<int, Tie> tie_models;
    for (const auto& entry : ties) if (entry.offset > 0) {
        tick(progress, "Decoding props");
        try {
            const auto blob = data.tail(entry.offset, "tie class");
            auto tie = gc::parse_tie_class(blob);
            Tie made;
            made.model = b.mesh(tie.mesh, std::format("tie_{}",entry.o_class), [&](int slot) {
                const auto& m = tie.materials.at(slot);
                const int texture = entry.texture_table_index(slot);
                return b.textures.contains({2,texture}) ? b.material(2,texture,m.clamp,false,false,m.opaque) : b.material(1,-1,0);
            }, {tie.colour.begin(), tie.colour.end()});
            try {
                auto light = gc::parse_tie_lighting(blob);
                made.lighting = static_cast<int>(b.l.tie_relight_classes.size());
                b.l.tie_relight_classes.push_back({std::move(light.normals), std::move(light.vertices), light.flat, std::move(light.positions), tie.scale});
            } catch (const AssetError&) {}
            tie_models[entry.o_class] = made;
        } catch (const AssetError&) {}
    }
    {
        const auto instances = gc::parse_tie_instances(gameplay);
        const auto slots = gc::parse_tie_slots(gameplay);
        std::vector<u32> lit;
        for (std::size_t n = 0; n < instances.size(); ++n) {
            const auto& i = instances[n];
            const auto tie = tie_models.find(i.o_class);
            if (tie == tie_models.end()) continue;
            tick(progress, "Lighting props");
            Instance placed; placed.model = tie->second.model;
            std::copy(i.matrix.begin(), i.matrix.end(), placed.matrix.begin()); placed.matrix[15] = 1;
            TieRelight relight;
            const auto colours = slots.find(static_cast<int>(n));
            if (colours != slots.end() && tie->second.lighting) {
                const auto& cls = b.l.tie_relight_classes[*tie->second.lighting];
                if (colours->second.size() >= cls.normals.size()) {
                    relight.cls = *tie->second.lighting; relight.light_set = u8(i.directional_lights & 0xf);
                    relight.first = static_cast<u32>(b.l.tie_slots.size()); relight.count = static_cast<u16>(cls.normals.size());
                    b.l.tie_slots.insert(b.l.tie_slots.end(), colours->second.begin(), colours->second.begin() + relight.count);
                    relight_tie(cls, std::span(b.l.tie_slots).subspan(relight.first, relight.count), placed.matrix,
                        std::span<const float,16>(b.l.light_sets.data() + relight.light_set * 16, 16), lit);
                    placed.lights = static_cast<int>(b.l.light_colours.size());
                    b.l.light_colours.insert(b.l.light_colours.end(), lit.begin(), lit.end());
                }
            }
            b.l.tie_relight.push_back(relight); b.l.instances[2].push_back(placed);
        }
    }

    // The shrubs, in the file's order as well.
    struct Shrub { unsigned model = 0; int normals = 0; r::ShrubClass shrub; };
    std::map<int, Shrub> shrub_models;
    for (const auto& entry : shrubs) if (entry.base.offset > 0) {
        tick(progress, "Decoding shrubs");
        try {
            const auto blob = data.tail(entry.base.offset, "shrub class");
            Shrub made; made.shrub = r::parse_shrub_class(blob);
            made.model = shrub_model(b, entry, made.shrub);
            made.normals = static_cast<int>(b.l.shrub_relight_classes.size());
            b.l.shrub_relight_classes.push_back(blob.read<std::array<std::array<std::int16_t,4>,24>>(blob.u32_at(0x2c), "shrub normals"));
            shrub_models[entry.base.o_class] = std::move(made);
        } catch (const AssetError&) {}
    }
    if (const auto at = gameplay.u32_at(0x40)) for (const auto& i : r::parse_shrub_instance_section(gameplay.tail(at, "shrubs"))) {
        const auto found = shrub_models.find(i.o_class);
        if (found == shrub_models.end()) continue;
        tick(progress, "Lighting shrubs");
        const auto& shrub = found->second;
        Instance placed; placed.model = shrub.model; const auto m = r::instance_world_matrix(i.matrix); std::memcpy(placed.matrix.data(), m.data(), 64);
        placed.lights = static_cast<int>(b.l.light_colours.size());
        for (const auto& c : r::light_shrub_instance(shrub.shrub, i, lights)) { u32 packed; std::memcpy(&packed, c.data(), 4); b.l.light_colours.push_back(packed); }
        LevelData::ShrubRelight relight; relight.cls = shrub.normals;
        const ByteView record(reinterpret_cast<const u8*>(&i), sizeof i);
        for (int k = 0; k < 3; ++k) relight.colour[k] = record.s32_at(0x50 + k * 4);
        relight.select = record.s32_at(0x60);
        b.l.instances[3].push_back(placed); b.l.shrub_relight.push_back(relight); b.l.shrub_billboards.push_back(-1);
    }

    // What the game loads over the level's classes: his looks, his wrenches, what he holds, and his
    // ship's hulls and paint jobs. A flight has no wrench or items.
    tick(progress, "Decoding characters and objects");
    std::vector<std::vector<u8>> looks, wrenches;
    for (int n = 0; n < d::GcDisc::kLooks; ++n) {
        auto pack = disc.hero_pack(n);
        int texture = 0;
        for (auto& image : pack_textures(pack.textures)) b.image(std::move(image), 1, look_texture(n, texture++));
        looks.push_back(std::move(pack.mesh));
    }
    std::vector<d::GcItem> items;
    if (!s.flight) {
        for (int n = 0; n < d::GcDisc::kWrenches; ++n) {
            auto pack = disc.hero_pack(d::GcDisc::kLooks + n);
            b.image(std::move(pack_textures(pack.textures).at(0)), 1, kItemTextures + n);
            wrenches.push_back(std::move(pack.mesh));
        }
        items = disc.items();
        for (std::size_t n = 0; n < items.size(); ++n)
            b.image(std::move(pack_textures(items[n].textures).at(0)), 1, kItemTextures + d::GcDisc::kWrenches + int(n));
    }
    for (int n = 0; n < d::GcDisc::kShipPaints; ++n) {
        const auto bytes = disc.ship_paint(n);
        b.l.swapped_textures[kShipPaintSwap].images.push_back(b.image(record_texture(bytes, 0), n ? 7 : 1, n ? n : kShipTexture));
    }
    b.l.swapped_textures[kShipPaintSwap].image = b.l.swapped_textures[kShipPaintSwap].images.at(0);

    Mobys out{b};
    const auto one = [](int texture) { return [texture](int) { return texture; }; };
    ByteView hero, wrench;
    for (const auto& entry : mobys) if (entry.offset > 0) {
        tick(progress, "Decoding characters and objects");
        const auto blob = data.tail(entry.offset, "moby class");
        if (entry.o_class == 0) {
            hero = blob; out.add(0, blob, [](int slot) { return look_texture(0, slot); }, ByteView(looks[0]));
        } else if (entry.o_class == kWrenchClass && !wrenches.empty()) {
            wrench = blob; out.add(kWrenchClass, blob, one(kItemTextures), ByteView(wrenches[0]));
        } else {
            // The game binds a face on an empty slot to his ship's picture, as it does every face of
            // a flight's flagged classes (the wings and other parts).
            const bool ship = entry.o_class == kShipClass || (s.flight && entry.unknown_8);
            const auto remap = [&](int slot) {
                const int texture = ship ? -1 : entry.texture_table_index(slot);
                return texture < 0 ? kShipTexture : texture;
            };
            out.add(entry.o_class, blob, remap); out.bangles(entry.o_class, blob, remap);
        }
    }
    if (!hero.empty()) for (int n = 1; n < d::GcDisc::kLooks; ++n) out.add(kLookClasses + n, hero, [n](int slot) { return look_texture(n, slot); }, ByteView(looks[n]));
    if (!wrench.empty()) for (int n = 1; n < d::GcDisc::kWrenches; ++n) out.add(kWrenchClasses + n, wrench, one(kItemTextures + n), ByteView(wrenches[n]));
    for (std::size_t n = 0; n < items.size(); ++n) {
        tick(progress, "Decoding weapons and gadgets");
        out.add(items[n].o_class, items[n].blob, one(kItemTextures + d::GcDisc::kWrenches + int(n)));
    }
    for (int n = 0; n < d::GcDisc::kShipBodies; ++n) {
        tick(progress, "Decoding ships");
        const auto hull = disc.ship_body(n);
        out.add(n ? kHullClasses + n : kShipClass, hull, one(kShipTexture));
    }
    scenery_bounds(b.l);
    return std::move(b.l);
}
}
