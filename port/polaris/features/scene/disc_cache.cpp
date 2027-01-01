// SPDX-License-Identifier: GPL-3.0-or-later
#include "polaris/features/scene/disc_cache.h"
#include "assets/disc/checksum.h"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#ifdef __SWITCH__
#include <unistd.h>
#endif
namespace openrac::scene {
namespace {
using assets::disc::Sha256;
constexpr std::uint64_t kMaximum = 768ull << 20;
struct Header {
    char magic[8] = {'O','R','N','X','C','A','C','H'};
    unsigned version = kDiscCacheVersion;
    unsigned vertex = sizeof(Vertex), primitive = sizeof(Primitive), instance = sizeof(Instance);
};
struct Writer {
    std::ofstream out;
    Sha256 hash;
    explicit Writer(const std::filesystem::path& p) : out(p, std::ios::binary | std::ios::trunc) {
        if (!out) throw std::runtime_error("Cannot create cache: " + p.string());
    }
    void bytes(const void* p, std::size_t n) {
        out.write(static_cast<const char*>(p), static_cast<std::streamsize>(n));
        if (!out || out.tellp() > static_cast<std::streamoff>(kMaximum)) throw std::runtime_error("Cache write failed or exceeds size limit");
        hash.update(std::span(static_cast<const std::uint8_t*>(p), n));
    }
    template<class T> void pod(const T& t) { static_assert(std::is_trivially_copyable_v<T>); bytes(&t, sizeof t); }
    template<class T> void vec(const std::vector<T>& v) {
        static_assert(std::is_trivially_copyable_v<T>, "a cached array's element is copied as bytes");
        pod(static_cast<std::uint32_t>(v.size())); bytes(v.data(), v.size() * sizeof(T)); }
    void str(const std::string& s) { pod(static_cast<std::uint32_t>(s.size())); bytes(s.data(), s.size()); }
    template<class T> void opt(const std::optional<T>& o) { pod(static_cast<std::uint8_t>(o.has_value())); if (o) pod(*o); }
    // A material holds its name and optionals, not plain bytes: field by field, in the order the
    // Reader's materials() reads them back.
    void materials(const std::vector<Material>& all) {
        pod(static_cast<std::uint32_t>(all.size()));
        for (const Material& m : all) {
            pod(m.image); pod(m.metal); pod(m.cutout); pod(m.blend); pod(m.clamp_s); pod(m.clamp_t); pod(m.added);
            pod(m.colour); pod(m.emission); pod(m.authored_emission); opt(m.bake_intensity);
            opt(m.bake_mesh_rgb); pod(m.bake_use_cutout); opt(m.source_slot); pod(m.emission_image);
            pod(m.emission_vertex_colour); pod(m.average_emission_for_bake); pod(m.emission_contrast);
            pod(m.diffuse_scale); str(m.name);
        }
    }
};
struct Reader {
    std::ifstream in;
    std::uint64_t remaining;
    Reader(const std::filesystem::path& p, std::uint64_t size) : in(p, std::ios::binary), remaining(size) {}
    void bytes(void* p, std::size_t n) {
        if (n > remaining || !in.read(static_cast<char*>(p), static_cast<std::streamsize>(n))) throw std::runtime_error("Truncated renderer cache");
        remaining -= n;
    }
    template<class T> void pod(T& t) { static_assert(std::is_trivially_copyable_v<T>); bytes(&t, sizeof t); }
    std::uint32_t count(std::size_t width, std::size_t limit) {
        std::uint32_t n; pod(n);
        if (n > limit || n > remaining / width) throw std::runtime_error("Invalid cache array size");
        return n;
    }
    template<class T> void vec(std::vector<T>& v) {
        static_assert(std::is_trivially_copyable_v<T>, "a cached array's element is copied as bytes");
        v.resize(count(sizeof(T), 12'000'000)); bytes(v.data(), v.size() * sizeof(T)); }
    void str(std::string& s) { s.resize(count(1, 4096)); bytes(s.data(), s.size()); }
    template<class T> void opt(std::optional<T>& o) {
        std::uint8_t has; pod(has);
        if (has > 1) throw std::runtime_error("Invalid cached optional");
        o.reset();
        if (has) { T v; pod(v); o = v; }
    }
    void materials(std::vector<Material>& all) {
        all.resize(count(sizeof(int), 1'000'000));
        for (Material& m : all) {
            pod(m.image); pod(m.metal); pod(m.cutout); pod(m.blend); pod(m.clamp_s); pod(m.clamp_t); pod(m.added);
            pod(m.colour); pod(m.emission); pod(m.authored_emission); opt(m.bake_intensity);
            opt(m.bake_mesh_rgb); pod(m.bake_use_cutout); opt(m.source_slot); pod(m.emission_image);
            pod(m.emission_vertex_colour); pod(m.average_emission_for_bake); pod(m.emission_contrast);
            pod(m.diffuse_scale); str(m.name);
        }
    }
};
// What Going Commando's levels have past the common part, which RAC1's end with (so theirs keep
// their bytes): what its ties and shrubs are lit again from, and the ship's paint jobs.
constexpr std::uint32_t kRac2Section = 0x32434152;  // "RAC2"
constexpr std::uint32_t kRac2Version = 2;
void write_rac2(Writer& w, const LevelData& l) {
    w.pod(kRac2Section); w.pod(kRac2Version);
    w.pod(static_cast<std::uint32_t>(l.tie_relight_classes.size()));
    for (const auto& c : l.tie_relight_classes) { w.vec(c.normals); w.vec(c.vertices); w.opt(c.flat); w.vec(c.positions); w.pod(c.scale); }
    w.vec(l.tie_relight); w.vec(l.tie_slots); w.vec(l.shrub_relight_classes); w.vec(l.shrub_relight);
    w.vec(l.shrub_billboards);
    for (const SwappedTexture& t : l.swapped_textures) { w.pod(t.image); w.vec(t.images); }
}
void read_rac2(Reader& r, LevelData& l) {
    std::uint32_t tag, version;
    r.pod(tag); r.pod(version);
    if (tag != kRac2Section) throw std::runtime_error("Trailing renderer cache data");
    if (version != kRac2Version) throw std::runtime_error("Renderer cache needs regeneration for this build");
    l.game = "rac2";
    l.tie_relight_classes.resize(r.count(1, 10000));
    for (auto& c : l.tie_relight_classes) { r.vec(c.normals); r.vec(c.vertices); r.opt(c.flat); r.vec(c.positions); r.pod(c.scale); }
    r.vec(l.tie_relight); r.vec(l.tie_slots); r.vec(l.shrub_relight_classes); r.vec(l.shrub_relight);
    r.vec(l.shrub_billboards);
    for (SwappedTexture& t : l.swapped_textures) { r.pod(t.image); r.vec(t.images); }
    // The renderer indexes with all of these.
    const auto index = [](std::int64_t i, std::size_t size) { return i >= -1 && i < static_cast<std::int64_t>(size); };
    for (const auto& c : l.tie_relight_classes) if (c.vertices.size() % 5 != 0 || c.positions.size() != c.normals.size() * 3) throw std::runtime_error("Invalid cached tie class");
    for (const auto& t : l.tie_relight) if (!index(t.cls, l.tie_relight_classes.size()) || t.first > l.tie_slots.size() || t.count > l.tie_slots.size() - t.first || t.light_set > 15) throw std::runtime_error("Invalid cached tie light");
    for (const auto& s : l.shrub_relight) if (!index(s.cls, l.shrub_relight_classes.size())) throw std::runtime_error("Invalid cached shrub light");
    for (int b : l.shrub_billboards) if (!index(b, l.models.size())) throw std::runtime_error("Invalid cached billboard");
    for (const SwappedTexture& t : l.swapped_textures) {
        if (!index(t.image, l.images.size())) throw std::runtime_error("Invalid cached paint job");
        for (int v : t.images) if (!index(v, l.images.size())) throw std::runtime_error("Invalid cached paint job");
    }
}
// What load_level works out from the files it reads and a cache holds the sources of: where each
// piece of the terrain is, and the class of each of the game's ties.
void complete(LevelData& l) {
    for (auto& m : l.models) for (auto& p : m.primitives) {
        if (p.terrain_fragment < 0 || p.index_count == 0) continue;
        const auto& first = l.vertices[l.indices[p.first_index]].position;
        renderer::Vec3 low{first[0], first[1], first[2]}, high = low;
        for (std::uint32_t i = p.first_index; i < p.first_index + p.index_count; ++i) {
            const auto& at = l.vertices[l.indices[i]].position;
            for (std::size_t axis = 0; axis < 3; ++axis) { low[axis] = std::min(low[axis], at[axis]); high[axis] = std::max(high[axis], at[axis]); }
        }
        for (std::size_t axis = 0; axis < 3; ++axis) p.terrain_middle[axis] = (low[axis] + high[axis]) / 2;
    }
    // The importers name a tie's model "tie_<class>".
    constexpr std::string_view kTie = "tie_";
    for (const auto& i : l.instances[static_cast<std::size_t>(Layer::Ties)]) {
        const std::string& name = l.models[i.model].name;
        l.tie_classes.push_back(name.starts_with(kTie) ? std::atoi(name.c_str() + kTie.size()) : -1);
    }
}
}
void write_disc_cache(const std::filesystem::path& file, const LevelData& l) {
    auto partial = file; partial += ".partial";
    std::filesystem::create_directories(file.parent_path());
    Writer w(partial);
    w.pod(Header{}); w.pod(l.level); w.pod(l.background); w.pod(l.bounds_min); w.pod(l.bounds_max);
    w.vec(l.vertices); w.vec(l.indices); w.materials(l.materials);
    w.pod(static_cast<std::uint32_t>(l.models.size()));
    for (const auto& m : l.models) { w.str(m.name); w.vec(m.primitives); w.pod(m.min); w.pod(m.max); w.pod(m.joints); }
    w.pod(static_cast<std::uint32_t>(l.images.size()));
    for (std::size_t i = 0; i < l.images.size(); ++i) {
        w.pod(l.images[i].width); w.pod(l.images[i].height); w.vec(l.images[i].pixels);
        w.str(l.image_paths[i]); w.pod(static_cast<std::uint8_t>(l.translucent_images[i]));
    }
    for (const auto& v : l.instances) w.vec(v);
    for (const auto& v : l.draw_distances) w.vec(v);
    w.vec(l.light_colours); w.vec(l.light_sets); w.vec(l.pvs.grid);
    w.pod(static_cast<std::uint32_t>(l.moby_classes.size()));
    for (const auto& [id, m] : l.moby_classes) { w.pod(id); w.pod(m.first); w.pod(static_cast<std::uint8_t>(m.second)); }
    if (l.game == "rac2") write_rac2(w,l);
    const auto digest = w.hash.finish();
    w.out.write(reinterpret_cast<const char*>(digest.data()), digest.size());
    w.out.close();
    if (w.out.fail()) throw std::runtime_error("Cannot flush renderer cache");
#ifdef __SWITCH__
    FILE* sync = std::fopen(partial.string().c_str(), "r+b");
    bool synced = sync && fsync(fileno(sync)) == 0;
    if (sync && std::fclose(sync) != 0) synced = false;
    if (!synced) throw std::runtime_error("Cannot flush renderer cache to SD");
#endif
    std::filesystem::rename(partial, file);
}
bool read_disc_cache(const std::filesystem::path& file, LevelData& level, std::string& error) {
    try {
        const auto size = std::filesystem::file_size(file);
        if (size < sizeof(Header) + 32 || size > kMaximum) throw std::runtime_error("Invalid renderer cache length");
        // Verify before interpreting records or allocating their arrays.
        std::ifstream verify(file, std::ios::binary);
        Sha256 hash;
        std::array<std::uint8_t, 65536> block;
        std::uint64_t left = size - 32;
        while (left) {
            auto n = static_cast<std::size_t>(std::min<std::uint64_t>(left, block.size()));
            if (!verify.read(reinterpret_cast<char*>(block.data()), n)) throw std::runtime_error("Cannot read renderer cache");
            hash.update(std::span(block.data(), n)); left -= n;
        }
        assets::disc::Sha256Digest expected;
        if (!verify.read(reinterpret_cast<char*>(expected.data()), expected.size()) || hash.finish() != expected) throw std::runtime_error("Renderer cache checksum failed; prepare this level again");
        Reader r(file, size - 32);
        Header h, want; r.pod(h);
        if (std::memcmp(&h, &want, sizeof h) != 0) throw std::runtime_error("Renderer cache needs regeneration for this build");
        LevelData l;
        l.dir = file.parent_path();
        r.pod(l.level); r.pod(l.background); r.pod(l.bounds_min); r.pod(l.bounds_max);
        r.vec(l.vertices); r.vec(l.indices); r.materials(l.materials);
        l.models.resize(r.count(1, 10000));
        for (auto& m : l.models) { r.str(m.name); r.vec(m.primitives); r.pod(m.min); r.pod(m.max); r.pod(m.joints); }
        const auto images = r.count(1, 10000);
        for (unsigned i = 0; i < images; ++i) {
            renderer::Rgba8Image image;
            r.pod(image.width); r.pod(image.height);
            if (image.width < 1 || image.width > 4096 || image.height < 1 || image.height > 4096) throw std::runtime_error("Invalid cached image dimensions");
            r.vec(image.pixels);
            if (image.pixels.size() != std::size_t(image.width) * image.height * 4) throw std::runtime_error("Invalid cached image size");
            l.images.push_back(std::move(image));
            std::string path; r.str(path); l.image_paths.push_back(std::move(path));
            std::uint8_t alpha; r.pod(alpha); l.translucent_images.push_back(alpha != 0);
        }
        for (auto& v : l.instances) r.vec(v);
        for (auto& v : l.draw_distances) r.vec(v);
        r.vec(l.light_colours); r.vec(l.light_sets); r.vec(l.pvs.grid);
        const auto classes = r.count(1, 10000);
        for (unsigned i = 0; i < classes; ++i) { int id; std::uint32_t model; std::uint8_t box; r.pod(id); r.pod(model); r.pod(box); if (model >= l.models.size()) throw std::runtime_error("Invalid cached class model"); l.moby_classes[id] = {model, box != 0}; }
        if (r.remaining != 0) read_rac2(r,l);
        if (r.remaining != 0) throw std::runtime_error("Trailing renderer cache data");
        for (auto i : l.indices) if (i >= l.vertices.size()) throw std::runtime_error("Invalid cached vertex index");
        for (const auto& m : l.models) for (const auto& p : m.primitives) {
            if (p.first_index > l.indices.size() || p.index_count > l.indices.size() - p.first_index || p.material < 0 || std::size_t(p.material) >= l.materials.size()) throw std::runtime_error("Invalid cached primitive");
        }
        for (const auto& m : l.materials) if (m.image < -1 || m.image >= int(l.images.size())) throw std::runtime_error("Invalid cached material");
        for (const auto& layer : l.instances) for (const auto& i : layer) if (i.model >= l.models.size()) throw std::runtime_error("Invalid cached instance");
        complete(l);
        level = std::move(l); return true;
    } catch (const std::exception& e) { error = e.what(); return false; }
}
}
