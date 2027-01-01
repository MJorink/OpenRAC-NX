// SPDX-License-Identifier: GPL-3.0-or-later
#include "polaris/features/scene/disc_cache.h"
#include "tests/check.h"
#include <algorithm>
#include <chrono>
#include <fstream>
using namespace openrac;
int main() {
    auto path = std::filesystem::temp_directory_path() / ("openrac-cache-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto file = path / "scene.orcache";
    scene::LevelData l;
    l.level = 3; l.vertices.resize(3); const float corners[2][3] = {{4,2,0},{0,0,-6}};
    std::copy_n(corners[0],3,l.vertices[1].position); std::copy_n(corners[1],3,l.vertices[2].position); l.indices = {0,1,2}; l.materials.resize(1);
    scene::Model model; model.name = "tie_71"; model.primitives.push_back({0,3,0}); model.primitives[0].terrain_fragment = 2; l.models.push_back(model);
    renderer::Rgba8Image image(1,1); image.pixels = {12,34,56,255};
    l.images.push_back(image); l.image_paths.push_back("test"); l.translucent_images.push_back(false);
    l.materials[0].image = 0; l.moby_classes[71] = {0,false};
    // A material's name and optionals are heap and flags, not plain bytes: they must survive.
    l.materials[0].name = "a material name longer than the short-string buffer";
    l.materials[0].cutout = true; l.materials[0].clamp_t = true; l.materials[0].added = 0.5f; l.materials[0].colour = {0.5f,0.25f,1,1};
    l.materials[0].bake_intensity = 2.5f; l.materials[0].source_slot = 7; l.materials[0].diffuse_scale = 0.75f;
    l.instances[2].push_back({0}); l.light_colours = {0x80776655}; l.pvs.grid = {1,2,3,4};
    scene::write_disc_cache(file,l);
    scene::LevelData loaded; std::string error;
    CHECK(scene::read_disc_cache(file,loaded,error));
    CHECK(loaded.level == 3 && loaded.vertices.size() == 3 && loaded.indices == l.indices);
    CHECK(loaded.images.size() == 1 && loaded.images[0].pixels == image.pixels);
    CHECK(loaded.moby_classes == l.moby_classes && loaded.light_colours == l.light_colours);
    CHECK(loaded.pvs.grid == l.pvs.grid && loaded.instances[2].size() == 1);
    // Worked out when read: the terrain's middles and the ties' classes.
    CHECK((loaded.models[0].primitives[0].terrain_middle == renderer::Vec3{2,1,-3}));
    CHECK(loaded.tie_classes == std::vector<int>(loaded.instances[2].size(),71));
    CHECK(loaded.materials.size() == 1);
    const scene::Material& m = loaded.materials[0];
    CHECK(m.image == 0 && m.name == l.materials[0].name && m.cutout && m.clamp_t && m.added == 0.5f && !m.blend);
    CHECK(m.colour == l.materials[0].colour && m.diffuse_scale == 0.75f);
    CHECK(m.bake_intensity == 2.5f && m.source_slot == 7 && !m.bake_mesh_rgb);
    // Going Commando's levels have a section of their own; the first game's files end before it.
    const auto common = std::filesystem::file_size(file);
    {
        auto gc = l; gc.game = "rac2";
        scene::TieRelightClass cls; cls.normals = {0x4000}; cls.vertices = {1,0,0,0,0}; cls.flat = 0x80112233; cls.positions = {1,2,3}; cls.scale = 0.5f;
        gc.tie_relight_classes = {cls}; gc.tie_relight = {{0,0,1,3},{}}; gc.tie_slots = {0x80808080};
        gc.shrub_relight_classes.resize(1); gc.shrub_relight = {{0,{4,5,6},2}}; gc.shrub_billboards = {-1};
        gc.swapped_textures[0] = {0,{0,0}};
        const auto other = path / "rac2.orcache";
        scene::write_disc_cache(other,gc);
        CHECK(std::filesystem::file_size(other) > common);
        scene::LevelData back;
        CHECK(scene::read_disc_cache(other,back,error));
        CHECK(back.game == "rac2" && back.tie_relight.size() == 2 && back.tie_relight[0].light_set == 3 && back.tie_relight[1].cls == -1);
        CHECK(back.tie_relight_classes.size() == 1 && back.tie_relight_classes[0].flat == cls.flat && back.tie_relight_classes[0].positions == cls.positions);
        CHECK(back.tie_slots == gc.tie_slots && back.shrub_relight[0].colour == gc.shrub_relight[0].colour && back.shrub_billboards == gc.shrub_billboards);
        CHECK(back.swapped_textures[0].image == 0 && back.swapped_textures[0].images == gc.swapped_textures[0].images && back.swapped_textures[1].image == -1);
        gc.swapped_textures[0].images = {9};
        scene::write_disc_cache(other,gc);
        CHECK(!scene::read_disc_cache(other,back,error));
        std::filesystem::remove(other);
    }
    {
        std::fstream corrupt(file,std::ios::in|std::ios::out|std::ios::binary);
        corrupt.seekp(100); corrupt.put('!');
    }
    CHECK(!scene::read_disc_cache(file,loaded,error));
    CHECK(error.find("checksum") != std::string::npos);
    std::filesystem::resize_file(file,8);
    CHECK(!scene::read_disc_cache(file,loaded,error));
    std::filesystem::remove(file); std::filesystem::remove(path);
    return test::result();
}
