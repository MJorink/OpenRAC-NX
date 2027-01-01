// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Deadlocked's profile for NTSC-U (game/common/profile.h): the camera, the view context and its fog,
// the live mobys, the scenery's records and the lights, read from game memory. It defines
// game_profile() for openrac-rac4-ntsc.
//
// The engine is Up Your Arsenal's (game/rac3-pal/profile.cpp); each block read here has that game's
// layout unless said. The main program carries the front end's copy of the engine, and frontbin and
// every level a copy of that copy, so one address serves them all: the main program's, relocated by
// OPENRAC_DATA (host/program.c). The scenery's words are only in the level programs: they are named
// in level 0's and relocated from there (scenery_matrices_level).

#include "game/common/profile.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "draw_distance_lists.h"
#include "game/common/draw_distance_list.h"
#include "game/common/guest_read.h"
#include "game/common/moby_proc.h"
#include "game/common/scenery_sway.h"
#include "game/rac4-ntsc/host/coop.h"
#include "game/rac4-ntsc/host/loading_scene.h"
#include "game/rac4-ntsc/host/render.h"
#include "openrac/guest.h"
#include "polaris/core/math.h"
#include "polaris/features/scene/level.h"

namespace openrac::game::rac4 {
namespace {

// ---- The main program's globals ----

// The camera's rows forward, left, up; the eye 0x20 before them and the view matrix 0x160 before, as
// Up Your Arsenal's (camera_build_view_matrices, 0x00446E90).
constexpr std::uint32_t kCameraRows = 0x00229BE0;
constexpr std::uint32_t kEye = kCameraRows - 0x20;
constexpr std::uint32_t kView = kCameraRows - 0x160;

// The view context (view_projection_setup's twin, 0x00447BA8), Up Your Arsenal's fields.
constexpr std::uint32_t kViewContext = 0x00237240;
constexpr std::uint32_t kNearPlane = kViewContext + 0xA0;
constexpr std::uint32_t kTanX = kViewContext + 0xB0;
constexpr std::uint32_t kTanY = kViewContext + 0xB4;
constexpr std::uint32_t kFocalX = kViewContext + 0xC0;
constexpr std::uint32_t kFocalY = kViewContext + 0xD4;
constexpr std::uint32_t kFogNear = kViewContext + 0x228;
constexpr std::uint32_t kFogFar = kViewContext + 0x22C;
constexpr std::uint32_t kFogNearF = kViewContext + 0x238;
constexpr std::uint32_t kFogFarF = kViewContext + 0x23C;
constexpr std::uint32_t kFogColour = kViewContext + 0x250;
constexpr std::uint32_t kBackground = kViewContext + 0x25C;

// The moby table: its start, the first spawned moby and its end (moby_spawn, 0x0046B930), and
// MobyProc's cap on their draw distance (0x00470BF0, lw $23 at $gp - 0x454B).
constexpr std::uint32_t kMobyStart = 0x002213F4;
constexpr std::uint32_t kMobyFirst = 0x0022140C;
constexpr std::uint32_t kMobyEnd = 0x00221410;
constexpr std::uint32_t kMobyCap = 0x00221434;

// The class tables (moby_init, 0x0046BA60): each slot's class data and its class number.
constexpr std::uint32_t kClassData = 0x00242C00;
constexpr std::uint32_t kClassNumbers = 0x00243470;
constexpr std::uint32_t kClassSlots = 0xF0;

// What MobyProc copies to the scratchpad: the occlusion mask, the four shadow directions and the
// light bank (16 sets, then 8 point lights).
constexpr std::uint32_t kOcclusion = 0x0023A880;
constexpr std::uint32_t kShadowDirections = 0x00242780;
constexpr std::uint32_t kLightBank = 0x0023F480;

// ---- The resident program's ----

// The hero's pack loaded for each player here (0x00461990): the skin's number, and its class data,
// which the player's moby has at +0x24.
constexpr std::uint32_t kHeroPacks = 0x001DFC60;
constexpr std::uint32_t kHeroPackSize = 0x20;
constexpr std::uint32_t kHeroPackClass = 0x04;

// The heroes' list, the hero's moby in his record, and whether a match is on (else the campaign).
constexpr std::uint32_t kHeroes = 0x003367B8;
constexpr std::uint32_t kHeroMoby = 0x2EF0;
constexpr std::uint32_t kMatch = 0x0021EDD4;

// The mission whose data is loaded, -1 for none (mission_current, 0x00653498 of level 1).
constexpr std::uint32_t kMission = 0x001711A8;

// The models a menu draws over its 2D (0x0046D708 makes them, 0x0046D860 draws them): eight mobys, and
// after them whether there are any, how far their window's centre is from the screen's, in the
// chip's sixteenths of a pixel, and the window's first and last column and line. And the screen's
// size (0x001D3F40).
constexpr std::uint32_t kModels = 0x00266A88;
constexpr std::uint32_t kModelCount = 8;
constexpr std::uint32_t kModelsActive = 0x20;
constexpr std::uint32_t kModelsShift = 0x24;
constexpr std::uint32_t kModelsCut = 0x2C;
constexpr float kChipPixel = 16.0f;
constexpr std::uint32_t kScreen = 0x001D3F40;

// ---- Level 0's ----

// The words that point at the ties' and shrubs' matrices and records (TieProc 0x006707F0, ShrubProc
// 0x00666FD0), the tables of their classes, and the frame counter both read.
constexpr std::array<std::uint32_t, 4> kScenery{0x00222DE0, 0x00222D54, 0x00222DD8, 0x00222D4C};
constexpr std::uint32_t kTieClasses = 0x0032C400;
constexpr std::uint32_t kShrubClasses = 0x00329960;
constexpr std::uint32_t kFrames = 0x0022218C;

// ---- The moby's own places ----

// The state, the draw distance (+0x32), the mode (+0x34), the alpha, the light word (+0x38) and the
// rows (+0xC0) are where Up Your Arsenal has them.
constexpr std::uint32_t kMobyState = 0x20;
constexpr std::uint32_t kMobySlot = 0x22;
constexpr std::uint32_t kMobyClassData = 0x24;
constexpr std::uint32_t kMobyOcclusion = 0x2E;
constexpr std::uint32_t kMobyPalette = 0x36;
constexpr std::uint32_t kMobyScale = 0x70;
constexpr std::uint32_t kMobyBangles = 0x74;
constexpr std::uint32_t kMobyClass = 0xBC;

// The export's classes that are not the game's numbers (extractor/moby_class.py, missions.py).
constexpr int kHeroClass = 9207;
constexpr int kHeroLookClasses = 6000;
constexpr int kHeroLooks = 17;
constexpr int kBangleClasses = 100'000;
constexpr int kBangles = 15;
constexpr int kMissionClasses = 1'000'000;
constexpr int kMissions = 64;

// Returns the loaded program's address for the main program's `address`.
std::uint32_t here(std::uint32_t address) {
    return OPENRAC_DATA(address);
}

// Returns the three floats at guest `address` as a vector.
renderer::Vec3 vec3(std::span<const std::uint8_t> ram, std::uint32_t address) {
    return {
        host::read_guest<float>(ram, address),
        host::read_guest<float>(ram, address + 4),
        host::read_guest<float>(ram, address + 8)
    };
}

// Reads a complete record's sphere in world units (the record's are 1/1024).
std::array<float, 4> moby_sphere(std::span<const std::uint8_t> ram, std::uint32_t address) {
    std::array<float, 4> sphere;

    std::memcpy(sphere.data(), ram.data() + address, sizeof(sphere));

    // A sphere with no radius or a value that is not finite is a record not built yet.
    if (!(sphere[3] > 0)
        || !std::ranges::all_of(sphere, [](float value) { return std::isfinite(value); })) {
        return {};
    }

    // To world units.
    for (float& component : sphere) {
        component /= 1024.0f;
    }

    return sphere;
}

// The class whose data the moby is drawn with (+0x24), when its slot (+0x22) says another class than
// its number, as Up Your Arsenal's; -1 for its own.
int drawn_class(std::span<const std::uint8_t> ram, std::uint32_t m, int class_id) {
    const std::uint32_t slot = host::read_guest<std::uint8_t>(ram, m + kMobySlot);
    const std::uint32_t data = host::read_guest<std::uint32_t>(ram, m + kMobyClassData);

    // The data must be the slot's own, or the number already says how it is drawn.
    if (slot >= kClassSlots || data == 0
        || host::read_guest<std::uint32_t>(ram, here(kClassData) + 4 * slot) != data) {
        return -1;
    }

    const int drawn = host::read_guest<std::int16_t>(ram, here(kClassNumbers) + 2 * slot);

    return drawn > 0 && drawn != class_id ? drawn : -1;
}

// The class a player of this console is drawn as: his skin's (extractor/deadlocked.py), which the
// game loads whole into one of two places; -1 for skin 0, the export's class 9207.
int hero_class(std::span<const std::uint8_t> ram, std::uint32_t m) {
    const std::uint32_t data = host::read_guest<std::uint32_t>(ram, m + kMobyClassData);
    const std::uint32_t second = kHeroPacks + kHeroPackSize;
    const bool is_second =
        data != 0 && host::read_guest<std::uint32_t>(ram, second + kHeroPackClass) == data;
    const int look = host::read_guest<std::int32_t>(ram, is_second ? second : kHeroPacks);

    return look > 0 && look < kHeroLooks ? kHeroLookClasses + look : -1;
}

// The suits of the campaign's third and fourth hero, whom only the port has: the game has room for the
// looks of two, and all looks move alike, so only what is drawn differs. The game's second armour is
// green in its other colour and yellow in its first, as their HUDs are; the third stands in while one
// of the first two heroes wears it. The one look that the game itself gives to everybody stays.
struct Suit {
    int model_class;
    int palette;
};

std::optional<Suit> added_hero_suit(std::span<const std::uint8_t> ram, std::uint32_t m) {
    constexpr int kFirstAdded = 2;
    constexpr int kLastAdded = 3;
    constexpr int kArmour = 1;
    constexpr int kOtherArmour = 2;
    constexpr int kForEverybody = 16;

    if (host::read_guest<std::int32_t>(ram, here(kMatch)) != 0) {
        return std::nullopt;
    }

    for (int slot = kFirstAdded; slot <= kLastAdded; ++slot) {
        const auto hero = host::read_guest<std::uint32_t>(
            ram, here(kHeroes) + 4 * static_cast<std::uint32_t>(slot)
        );

        if (hero == 0 || hero + kHeroMoby + 4 > ram.size()
            || host::read_guest<std::uint32_t>(ram, hero + kHeroMoby) != m) {
            continue;
        }

        const int first = host::read_guest<std::int32_t>(ram, kHeroPacks);
        const int second = host::read_guest<std::int32_t>(ram, kHeroPacks + kHeroPackSize);

        if (first == kForEverybody || second == kForEverybody) {
            return std::nullopt;
        }

        // Online a player may have chosen a look, by the same number as the first two.
        const int chosen = rac4_coop_skin(slot);

        if (chosen > 0 && chosen < kHeroLooks && chosen != kArmour) {
            return Suit{kHeroLookClasses + chosen, 0};
        }

        const bool worn = first == kArmour || second == kArmour;

        return Suit{
            kHeroLookClasses + (worn ? kOtherArmour : kArmour), slot == kFirstAdded ? 1 : 0
        };
    }

    return std::nullopt;
}

// The palette a moby is drawn with (moby_upload_palettes, 0x0046CEA0): bits 11 to 14 of +0x36 when
// bit 15 is set, else 0, the class's own.
int moby_palette(std::span<const std::uint8_t> ram, std::uint32_t m) {
    const unsigned word = host::read_guest<std::uint16_t>(ram, m + kMobyPalette);

    return (word & 0x8000u) != 0 ? static_cast<int>((word >> 11) & 0xFu) : 0;
}

// The first class number of the loaded mission's own models (extractor/missions.py); 0 for none.
int mission_classes(std::span<const std::uint8_t> ram) {
    const int mission = host::read_guest<std::int32_t>(ram, kMission);

    return mission >= 0 && mission < kMissions ? kMissionClasses * (mission + 1) : 0;
}

// Returns a moby's matrix: its rows at +0xC0 times `scale`, and its position `pos`; none when a row
// has no length yet.
std::optional<renderer::Mat4> placed_matrix(
    std::span<const std::uint8_t> ram, std::uint32_t m, const renderer::Vec3& pos, float scale
) {
    renderer::Mat4 matrix = renderer::identity();

    // Each row is the image of one axis: a column of the matrix.
    for (std::uint32_t axis = 0; axis < 3; ++axis) {
        const renderer::Vec3 row = vec3(ram, m + 0xC0 + 0x10 * axis);
        const float length = row[0] * row[0] + row[1] * row[1] + row[2] * row[2];

        // A row of zero length is a moby not built yet.
        if (!std::isfinite(length) || length <= 1.0e-6f) {
            return std::nullopt;
        }

        // Its x, y and z.
        for (std::uint32_t i = 0; i < 3; ++i) {
            matrix[4 * axis + i] = row[i] * scale;
        }
    }

    // The position is the last column.
    for (std::uint32_t i = 0; i < 3; ++i) {
        matrix[12 + i] = pos[i];
    }

    return matrix;
}

// Returns a moby's placement from its complete record, none when it has none yet.
std::optional<host::LiveMoby> read_live_moby(std::span<const std::uint8_t> ram, std::uint32_t m) {
    // A record that is null or runs past main memory is no moby.
    if (m == 0 || m + 0x100 > ram.size()) {
        return std::nullopt;
    }

    const renderer::Vec3 pos = vec3(ram, m + 0x10);
    const float scale = host::read_guest<float>(ram, m + kMobyScale);

    // A position or scale that is not sane is a record not built yet.
    if (!std::ranges::all_of(pos, [](float value) { return std::isfinite(value); })
        || !std::isfinite(scale) || scale <= 0.0f || scale > 1000.0f) {
        return std::nullopt;
    }

    const auto matrix = placed_matrix(ram, m, pos, scale);

    // A row of zero length is a moby not built yet.
    if (!matrix) {
        return std::nullopt;
    }

    host::LiveMoby live;

    live.address = m;
    live.class_id = host::read_guest<std::int16_t>(ram, m + kMobyClass);
    live.model_class =
        live.class_id == kHeroClass ? hero_class(ram, m) : drawn_class(ram, m, live.class_id);
    live.palette = moby_palette(ram, m);

    if (const auto suit = live.class_id == kHeroClass ? added_hero_suit(ram, m) : std::nullopt) {
        live.model_class = suit->model_class;
        live.palette = suit->palette;
    }

    live.occlusion = host::read_guest<std::uint16_t>(ram, m + kMobyOcclusion);
    live.world_sphere = moby_sphere(ram, m);
    live.matrix = *matrix;

    return live;
}

// Names `part`, the class `number` of the level or one of its bangles, as the loaded mission's model
// of it, which the level may not have.
void from_mission(host::LiveMoby& part, int mission, int number) {
    // No mission: the level's.
    if (mission == 0) {
        part.model_class = number;
        return;
    }

    part.model_class = mission + number;
    part.fallback_class = number;
}

// Adds `live` to `mobys` once for each part the game draws of it: its class's mesh, its bangles
// (Up Your Arsenal's word, at +0x74: bit 15 clear, the mesh and the bangles of the bits set; set,
// those alone, bangle 0 for none).
void add_drawn_parts(
    std::span<const std::uint8_t> ram, host::LiveMoby live, std::vector<host::LiveMoby>& mobys
) {
    const auto word = host::read_guest<std::int16_t>(ram, live.address + kMobyBangles);
    const int owner = live.model_class > 0 ? live.model_class : live.class_id;
    const int mission = live.class_id == kHeroClass ? 0 : mission_classes(ram);

    // The mesh, unless the word asks for bangles alone.
    if (word >= 0) {
        host::LiveMoby mesh = live;

        // Its own class needs no name but in a mission.
        if (mission != 0 && owner > 0) {
            from_mission(mesh, mission, owner);
        }

        mobys.push_back(mesh);
    }

    // No bangle, or no class whose bangles could be drawn.
    if (word == 0 || owner <= 0) {
        return;
    }

    unsigned mask = static_cast<std::uint16_t>(word) & 0x7FFFu;

    mask = word < 0 ? std::max(mask, 1u) : mask;

    // Each bangle whose bit is set is a part of its own.
    for (int bangle = 0; bangle < kBangles; ++bangle) {
        // Only the bangles the word names are drawn.
        if ((mask & (1u << bangle)) != 0) {
            host::LiveMoby part = live;

            from_mission(part, mission, kBangleClasses + owner * 16 + bangle);
            part.model_only = true;
            mobys.push_back(part);
        }
    }
}

// Returns the low byte of the word at `address` as a colour channel from 0 to 1.
float colour_byte(std::span<const std::uint8_t> ram, std::uint32_t address) {
    return static_cast<float>(host::read_guest<std::uint32_t>(ram, address) & 0xFF) / 255.0f;
}

// Reads the camera's position and axes, and what MobyProc tests each moby's distance against.
void read_camera(std::span<const std::uint8_t> ram, host::GameState& s) {
    s.camera_position = vec3(ram, here(kEye));
    s.forward = vec3(ram, here(kCameraRows));
    s.left = vec3(ram, here(kCameraRows) + 0x10);
    s.up = vec3(ram, here(kCameraRows) + 0x20);

    host::GameState::MobyView moby_view;

    // The view matrix's third column, one row at a time.
    for (std::uint32_t i = 0; i < 3; ++i) {
        moby_view.depth_axis[i] = host::read_guest<float>(ram, here(kView) + 0x08 + 0x10 * i);
    }

    moby_view.near_plane = host::read_guest<float>(ram, here(kNearPlane));
    moby_view.draw_cap = host::read_guest<std::int32_t>(ram, here(kMobyCap));
    s.moby_view = moby_view;
}

// Reads the field of view and the focal lengths, each only when it is in a sane range: a view
// context not set yet keeps the window's defaults.
void read_lens(std::span<const std::uint8_t> ram, host::GameState& s) {
    const float tx = host::read_guest<float>(ram, here(kTanX));
    const float ty = host::read_guest<float>(ram, here(kTanY));

    // The tangents of half the view.
    if (tx > 0.05f && tx < 10.0f && ty > 0.05f && ty < 10.0f) {
        s.tan_half_fov_x = tx;
        s.tan_half_fov_y = ty;
    }

    const float fx = host::read_guest<float>(ram, here(kFocalX)) * 32.0f;
    const float fy = host::read_guest<float>(ram, here(kFocalY)) * 32.0f;

    // The focal lengths.
    if (fx > 16.0f && fx < 4096.0f && fy > 16.0f && fy < 4096.0f) {
        s.focal_x = fx;
        s.focal_y = fy;
    }
}

// Reads the fog's colour and distances and the background colour.
void read_fog(std::span<const std::uint8_t> ram, host::GameState& s) {
    std::array<float, 3> background{};

    // The three channels, one word each.
    for (std::uint32_t c = 0; c < 3; ++c) {
        s.fog_colour[c] = colour_byte(ram, here(kFogColour) + 4 * c);
        background[c] = colour_byte(ram, here(kBackground) + 4 * c);
    }

    s.fog_near = host::read_guest<float>(ram, here(kFogNear));
    s.fog_far = host::read_guest<float>(ram, here(kFogFar));
    s.fog_near_f = host::read_guest<float>(ram, here(kFogNearF));
    s.fog_far_f = host::read_guest<float>(ram, here(kFogFarF));
    s.background_colour = background;
}

// Appends the drawn parts of each live moby of the table to `mobys`; nothing when the table is
// empty, out of memory or not whole records.
void read_moby_table(std::span<const std::uint8_t> ram, std::vector<host::LiveMoby>& mobys) {
    const auto ram_size = static_cast<std::uint32_t>(ram.size());
    const auto pointer = [&](std::uint32_t word) {
        return openrac_guest_ram_address_for_size(
            host::read_guest<std::uint32_t>(ram, here(word)), ram_size
        );
    };
    const std::uint32_t start = pointer(kMobyStart), spawned = pointer(kMobyFirst);
    const std::uint32_t end = pointer(kMobyEnd);
    // The start is used when it lines up with the first spawned moby on whole records.
    const std::uint32_t first =
        start != 0 && start < spawned && (spawned - start) % 0x100 == 0 ? start : spawned;

    // A table that is empty, out of memory or not whole records has no mobys to read.
    if (first == 0 || end <= first || end > ram.size() || (end - first) % 0x100 != 0) {
        return;
    }

    // Each record of the table.
    for (std::uint32_t m = first; m < end; m += 0x100) {
        // A state with its sign bit set is no moby any more (deleted, or the end of the used part).
        if (host::read_guest<std::uint8_t>(ram, m + kMobyState) >= 0x80) {
            continue;
        }

        // A record not built yet is left out.
        if (const auto live = read_live_moby(ram, m)) {
            add_drawn_parts(ram, *live, mobys);
        }
    }
}

// The classes enhanced lighting's rim marks as gameplay subjects: the hero, and the crates
// (extractor's names: 500 to 512 as in the other games).
bool essential_moby(int class_id) {
    return class_id == kHeroClass || (class_id >= 0x1F4 && class_id <= 0x200);
}

// The game's profile: its memory read, and what its engine does otherwise.
// ---- The weapon upgrade's frame ----

// The class (0x004EABC8's last): one flat model over the whole picture, 48 by 36 with its rim past the
// 4:3 picture's sides; it stands 0.35 before the camera at a scale of 0.01, where half of that
// picture's width is this much of the model (0x004EDB80, and the view's 0.55501467 radians).
constexpr int kUpgradeFrame = 0x2715;
constexpr float kUpgradeFrameHalf = 21.71f;

// Gives the frame's corner pieces joints of their own, 1 on the left and 2 on the right, so that a
// wider picture has them at its sides, whole and unstretched. The edges between them and the middle
// get longer; they are one colour along. A model of any other shape is left alone.
void upgrade_frame_sides(scene::LevelData& level) {
    const auto found = level.moby_classes.find(kUpgradeFrame);

    // A level without it, or a mod's model in its place.
    if (found == level.moby_classes.end() || found->second.second
        || found->second.first >= level.models.size()) {
        return;
    }

    const scene::Model& model = level.models[found->second.first];
    std::vector<std::uint32_t> used;

    // The vertices of its triangles.
    for (const scene::Primitive& part : model.primitives) {
        for (std::uint32_t i = 0; i < part.index_count; ++i) {
            const std::size_t at = std::size_t{part.first_index} + i;

            if (at >= level.indices.size() || level.indices[at] >= level.vertices.size()) {
                return;
            }

            used.push_back(level.indices[at]);
        }
    }

    constexpr float kMiddle = 0.01f, kSide = 15.0f;

    const auto known = [&](std::uint32_t v) {
        const float across = std::fabs(level.vertices[v].position[0]);

        return across < kMiddle || across > kSide;
    };

    // Nothing of the retail model lies between its middle and its corner pieces.
    if (!std::ranges::all_of(used, known)) {
        return;
    }

    // Each vertex wholly on its part's joint.
    for (const std::uint32_t v : used) {
        scene::Vertex& vertex = level.vertices[v];
        const float across = vertex.position[0];

        vertex.joints[0] = across < -kMiddle ? 1 : across > kMiddle ? 2 : 0;
        vertex.weights[0] = 1.0f;
    }
}

class Profile final : public host::GameProfile {
public:
    [[nodiscard]] taunter::GameSound sound() const override {
        return {.library = taunter::LibraryVersion::Third};
    }

    [[nodiscard]] host::GameState read_state(
        std::span<const std::uint8_t> ram, int /*level*/
    ) const override {
        host::GameState s;

        read_camera(ram, s);
        read_lens(ram, s);
        read_fog(ram, s);
        read_moby_table(ram, s.mobys);

        return s;
    }

    [[nodiscard]] std::optional<host::LiveMoby> read_moby(
        std::span<const std::uint8_t> ram, std::uint32_t moby
    ) const override {
        return read_live_moby(ram, moby);
    }

    // With its bangles, and as its mission has it.
    void add_moby(
        std::span<const std::uint8_t> ram, std::uint32_t moby, std::vector<host::LiveMoby>& mobys
    ) const override {
        // A record not built yet adds nothing.
        if (const auto live = read_live_moby(ram, moby)) {
            add_drawn_parts(ram, *live, mobys);
        }
    }

    // The weapon upgrade's frame has sides of its own.
    [[nodiscard]] LevelGeometryPreparer level_geometry_preparer() const override {
        return upgrade_frame_sides;
    }

    [[nodiscard]] bool prepares_every_renderer() const override { return true; }

    [[nodiscard]] std::vector<std::array<float, 16>> parts_in_wide_picture(
        int class_id, float wider
    ) const override {
        // A 4:3 picture shows the frame as it is.
        if (class_id != kUpgradeFrame || wider <= 1.001f) {
            return {};
        }

        std::vector<std::array<float, 16>> parts(3, renderer::identity());

        parts[1][12] = -kUpgradeFrameHalf * (wider - 1.0f);
        parts[2][12] = kUpgradeFrameHalf * (wider - 1.0f);
        return parts;
    }

    // A local game is for up to four (host/pad.c).
    [[nodiscard]] int pad_ports() const override { return 4; }

    // One of the models over a menu's 2D, by its place among the eight.
    [[nodiscard]] std::optional<host::ModelWindow> model_window(
        std::span<const std::uint8_t> ram, std::uint32_t moby
    ) const override {
        const std::uint32_t models = here(kModels);
        const int width = host::read_guest<std::int32_t>(ram, kScreen);
        const int height = host::read_guest<std::int32_t>(ram, kScreen + 4);

        // No models, or no screen set up yet.
        if (moby == 0 || width <= 0 || height <= 0
            || host::read_guest<std::int32_t>(ram, models + kModelsActive) == 0) {
            return std::nullopt;
        }

        // Its window is the same for all eight.
        for (std::uint32_t i = 0; i < kModelCount; ++i) {
            if (host::read_guest<std::uint32_t>(ram, models + 4 * i) == moby) {
                const int x = host::read_guest<std::int32_t>(ram, models + kModelsShift);
                const int y = host::read_guest<std::int32_t>(ram, models + kModelsShift + 4);

                const auto cut = [&](std::uint32_t side) {
                    return static_cast<float>(
                        host::read_guest<std::int32_t>(ram, models + kModelsCut + 4 * side)
                    );
                };
                const auto wide = static_cast<float>(width);
                const auto high = static_cast<float>(height);

                return host::ModelWindow{
                    {static_cast<float>(x) / kChipPixel / (0.5f * wide),
                     static_cast<float>(y) / kChipPixel / (0.5f * high)},
                    // The last column and line are seen.
                    {cut(0) / wide, cut(2) / high, (cut(1) + 1.0f) / wide, (cut(3) + 1.0f) / high}
                };
            }
        }

        return std::nullopt;
    }

    // MobyProc's instructions are Up Your Arsenal's: undrawn past its draw distance (+0x32, at most
    // the cap), faded over the last 16 units (0x00470FB8 to 0x00471100). A vehicle fades in with its light.
    std::optional<std::uint8_t> moby_distance_fade(
        const std::uint8_t* moby, const host::GameState& state
    ) const override {
        const std::optional<std::uint8_t> fade = host::moby_proc_distance_fade(moby, state);
        const int arrival = rac4_arrival_fade(moby);

        return fade && arrival < *fade ? static_cast<std::uint8_t>(arrival) : fade;
    }

    // A menu's models (the skins, the weapons) are drawn over what it drew before them, and one drawn
    // into a narrow buffer goes there, as Up Your Arsenal's.
    [[nodiscard]] bool own_mobys_split_the_2d() const override { return true; }

    [[nodiscard]] bool own_mobys_into_narrow_buffers() const override { return true; }

    [[nodiscard]] bool has_levels() const override { return true; }

    [[nodiscard]] bool marked_glow() const override { return true; }

    [[nodiscard]] bool has_title_world() const override { return false; }

    // The front end is 2D alone: its frames between ticks need no camera.
    [[nodiscard]] bool frames_between_without_camera() const override { return true; }

    // A moby's animation is a pointer to its sequence, a time in frames and a speed (+0x40 to +0x55);
    // the joints the game makes of it are read instead (moby_update_pose, 0x0046EDD8). The byte the
    // other games have at the third place of these fields, the sequence's number, is at +0x54.
    [[nodiscard]] bool moby_built_joints() const override { return true; }

    [[nodiscard]] std::uint32_t moby_anim_fields() const override { return 0x52; }

    // The glow list's colour (0x004720C8), the shine distance (0x00471220), the update function
    // (moby_update_all, level 0's 0x005FE910), the pvars and the angles (moby_update_bounds).
    [[nodiscard]] std::uint32_t moby_glow_word() const override { return 0x60; }

    [[nodiscard]] std::uint32_t moby_shine() const override { return 0x66; }

    // MobyProc (0x004719D0) sends such a moby twice, by the rows at 0x003DA650: its depth alone
    // (TEST 0x52001), then its colour alone against it (0x51001). The holograms.
    [[nodiscard]] unsigned moby_whole_mode() const override { return 0x2000; }

    [[nodiscard]] std::uint32_t moby_update() const override { return 0xA8; }

    [[nodiscard]] std::uint32_t moby_pvars() const override { return 0xAC; }

    [[nodiscard]] std::uint32_t moby_rotation() const override { return 0xF0; }

    // Shadow volumes, as Up Your Arsenal's, but the slab's fields and axis are this game's
    // (scene::kRac4ShadowSlab).
    [[nodiscard]] std::uint32_t shadow_directions() const override { return kShadowDirections; }

    [[nodiscard]] bool shadow_slab_on_up_axis() const override { return true; }

    [[nodiscard]] scene::MobyShadowSlab moby_shadow_slab() const override {
        return scene::kRac4ShadowSlab;
    }

    [[nodiscard]] bool hero_shadow_in_sets() const override { return true; }

    [[nodiscard]] std::uint32_t light_bank() const override { return here(kLightBank); }

    [[nodiscard]] std::uint32_t occlusion_mask() const override { return here(kOcclusion); }

    [[nodiscard]] scene::PointLightRules point_light_rules() const override {
        return scene::PointLightRules::ByLuminance;
    }

    [[nodiscard]] bool gameplay_essential(int class_id) const override {
        return essential_moby(class_id);
    }

    // The places in draw_distance_places.tsv, where the levels keep a mission's mobys in store. The
    // split-screen numbers 21 to 35 are the story's levels 1 to 15 again (host/program.c).
    [[nodiscard]] bool keeps_game_draw_distance_at(
        int level, const renderer::Vec3& at
    ) const override {
        static const host::DrawDistancePlaces places{host::kRac4DrawDistancePlaces};

        return places.has(level > 20 && level <= 35 ? level - 20 : level, at);
    }

    // The game's state (0x0021DDB4, host/rac4_game.h): 2 a scene, 3 the pause menu, 4 an overlay
    // (vendor, quick select and messages) over the world as it stopped.
    [[nodiscard]] std::optional<std::uint32_t> cutscene_mode() const override { return 2; }

    [[nodiscard]] std::optional<std::uint32_t> pause_mode() const override { return 3; }

    // Levels where many of the mobys' places see no sun (rays against the level's collision towards
    // light set 0: 0.38 to 0.68 of them, and 0.26 in level 11, whose start is indoors; the others
    // have 0.06 to 0.33), by the story's numbers. The sun's shadow maps took a quarter of their light.
    [[nodiscard]] bool keeps_unbaked_shadows(int level) const override {
        constexpr std::array kInShade{1, 2, 10, 11, 14, 15, 42, 46, 50, 51, 62, 66, 70};
        const int story = level > 20 && level <= 35 ? level - 20 : level;

        return std::ranges::find(kInShade, story) != kInShade.end();
    }

    [[nodiscard]] bool keeps_unbaked_colours() const override { return true; }

    // Frontbin, the front end's own program, is level 99 here: 2D alone.
    [[nodiscard]] bool level_is_menus(int number) const override { return number == 99; }

    [[nodiscard]] std::optional<std::uint32_t> freeze_mode() const override { return 4; }

    // Every 2D writer and world strip of the game is recorded (host/ui2d.c, host/render.c); none
    // leaves packets in the list.
    [[nodiscard]] bool world_in_commands() const override { return true; }

    // The world of the loading screen that plays, a pack of its own on the disc (level_change_begin,
    // 0x004F3DA8, picks it by the trip): exported as levels 95 to 97 (extractor/level.py,
    // load_wad_loading).
    [[nodiscard]] int loading_world() const override {
        constexpr int kBeforeFirst = 94;

        return kBeforeFirst + std::clamp(rac4_loading_scene(), 1, 3);
    }

    // The player's paint job, over the first set of ready-made pictures: func_00462080 loads job n
    // of 12 and keeps n (-1 before the first).
    [[nodiscard]] scene::TextureVariants texture_variants(
        std::span<const std::uint8_t> ram
    ) const override {
        constexpr std::uint32_t kPaintLoaded = 0x001DFCA0;
        constexpr int kPaints = 12;

        return {
            -1, -1, scene::known_variant(host::read_guest<std::int32_t>(ram, kPaintLoaded), kPaints)
        };
    }

    // The first player's hero (host/rac4_game.h HERO_POINTERS; 0 in the menus), whose short at
    // +0x2FE counts the updates off the ground: Up Your Arsenal's +0x36E (func_0051C940 adds to it
    // and func_00534D70 lets him fall from 5 on, as that game's hero_ground_probe and transitions).
    [[nodiscard]] std::uint32_t hero_state() const override { return 0x003367B8; }

    [[nodiscard]] bool hero_state_is_pointer() const override { return true; }

    [[nodiscard]] std::uint32_t hero_air_frames() const override { return 0x2FE; }

    // L00_005962F8 sends all the views before its two waits.
    [[nodiscard]] bool interpolates_split_screen() const override { return true; }

    [[nodiscard]] bool interpolates_effect_quads() const override { return true; }

    // Sent as they lie (0x00490C50's table of them): sparks, smoke, casings, stones and lightning.
    [[nodiscard]] bool particles_tiled() const override { return true; }

    [[nodiscard]] std::array<std::uint32_t, 4> scenery_matrices() const override {
        return kScenery;
    }

    [[nodiscard]] int scenery_matrices_level() const override { return 0; }

    // TieProc's cap (lw $17 at $gp - 0x2B57) and the terrain's words (CullAndEmitTfrags, 0x004E3038;
    // level 0's 0x00222D90) from the word of the ties' records: four more words between them than in
    // Up Your Arsenal, one more before them.
    [[nodiscard]] std::uint32_t tie_cap_after_records() const override { return 0x50; }

    [[nodiscard]] std::uint32_t terrain_before_tie_records() const override { return 0x48; }

    // TieProc's classes (level 0's 0x006707F0 and 0x00671770). Sarathos's first camera stands
    // inside a rock, which shows nothing from within: only its back faces are there.
    [[nodiscard]] std::uint32_t tie_class_table() const override { return kTieClasses; }

    [[nodiscard]] std::array<std::vector<std::array<float, 2>>, 2> scenery_sway(
        std::span<const std::uint8_t> ram, int level
    ) const override {
        // The front end has no scenery, nor the words of it.
        if (level < 0 || level >= kFrontbin) {
            return {};
        }

        const auto word = [](std::uint32_t address) {
            return openrac_relocate_level_data(0, address);
        };

        return host::scenery_sway(
            ram,
            {
                .tie_classes = word(kTieClasses),
                .tie_globals = word(kScenery[2]) - 4,
                .shrub_classes = word(kShrubClasses),
                .shrub_globals = word(kScenery[3]) - 8,
                .frames = word(kFrames),
                .eye = here(kEye),
            },
            host::kRac3TieSway
        );
    }

    // The pad's read (0x0048FB70), Up Your Arsenal's: |byte - 0x7F| from 0x30, over 76.
    [[nodiscard]] std::array<int, 2> stick_dead_zone() const override { return {0x30, 0x4C}; }

private:
    // frontbin's overlay number (host/program.c).
    static constexpr int kFrontbin = 99;
};

// The one instance, a constant for the program's life.
const Profile kProfile;

}  // namespace
}  // namespace openrac::game::rac4

namespace openrac::host {

const GameProfile& game_profile(std::string_view /*game*/) {
    return game::rac4::kProfile;
}

}  // namespace openrac::host
