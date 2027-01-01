// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The levels as the program reads them: each level's program, for the runtime's relocation of the
// functions levels share (load_level_program), and --check-levels, which reads every extracted
// level as the window would, optionally with --mods overrides (check_levels).

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "common/breadcrumbs.h"
#include "common/log.h"
#include "game/common/lib/program_records.h"
#include "openrac/elf.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/memory.h"
#include "program/program.h"

#ifdef OPENRAC_HAS_DISC
#include "assets/disc/disc.h"
#include "assets/disc/later_level.h"
#endif
#ifdef OPENRAC_FRONTEND
#include "polaris/features/scene/level.h"
#endif

namespace openrac::program {
namespace {

#ifdef OPENRAC_HAS_DISC
// Going Commando's programs (games/rac2/decomp/docs/build/levels.md): G/LEVELn.WAD, which holds level n but
// for the museum, level 30, in G/LEVEL21.WAD. Its word pair at +0x10 gives the level data's sector,
// which opens with the (offset, size) of the program. The image is opened once.
bool rac2_level_program(int level, std::vector<std::uint8_t>* bytes) {
    constexpr int kMuseum = 30;
    constexpr int kMuseumFile = 21;
    constexpr std::uint64_t kSector = 2048;
    static std::optional<assets::disc::IsoImage> iso;
    static bool tried = false;
    // The disc's files, read through their sector map (assets/disc/sector_map.h).
    const fs::path image = g_options.data / "iso_data" / openrac_game.game;

    // A disc that cannot be read is warned about once a level and gives no program.
    try {
        // The image is opened on the first call only, and a failure is not tried again.
        if (!tried) {
            tried = true;
            iso.emplace(assets::disc::IsoImage::open(image));
        }

        // The image did not open.
        if (!iso) {
            return false;
        }

        // Reads the little-endian word at `at` of `from`.
        const auto word = [](const std::vector<std::uint8_t>& from, std::size_t at) {
            std::uint32_t value = 0;
            std::memcpy(&value, from.data() + at, sizeof(value));
            return value;
        };
        const std::string name =
            std::format("G/LEVEL{}.WAD", level == kMuseum ? kMuseumFile : level);
        const assets::disc::IsoEntry* file = iso->find(name);

        // This disc has no file for the level.
        if (file == nullptr) {
            return false;
        }

        // The file's first 0x18 bytes hold the level's number at +0x08 (assumed).
        const std::uint64_t start = file->lba * kSector;
        const std::vector<std::uint8_t> head = iso->read_bytes(start, 0x18);

        // A file that holds another level is not this level's program.
        if (static_cast<int>(word(head, 0x08)) != level) {
            return false;
        }

        const std::uint64_t data = start + word(head, 0x10) * kSector;
        const std::vector<std::uint8_t> slot = iso->read_bytes(data, 8);

        *bytes = iso->read_bytes(data + word(slot, 0), word(slot, 4));
        return !bytes->empty();
    } catch (const std::exception& e) {
        log::warn("level {}'s program cannot be read from {}: {}", level, image.string(), e.what());
        return false;
    }
}
#endif

#ifdef OPENRAC_HAS_DISC
// Up Your Arsenal's programs, a part of each level's data (assets/disc/later_level.h). The functions
// every level carries are written with Veldin's (level 1's) addresses, so any level other than
// Veldin needs Veldin's program to pair them.
// Deadlocked also needs its front end (program 99) to pair the code each level shares with it.
bool later_level_program(int level, std::vector<std::uint8_t>* bytes, bool deadlocked) {
    static std::optional<assets::disc::IsoImage> iso;
    static std::vector<std::uint8_t> toc;
    static bool tried = false;
    // The disc's files, read through their sector map (assets/disc/sector_map.h).
    const fs::path image = g_options.data / "iso_data" / openrac_game.game;

    // A disc that cannot be read is warned about and gives no program.
    try {
        // The image and its table of contents are read on the first call only.
        if (!tried) {
            tried = true;
            iso.emplace(assets::disc::IsoImage::open(image));
            toc = assets::disc::read_later_toc(*iso);
        }

        // The image did not open, or it has no table of contents.
        if (!iso || toc.empty()) {
            return false;
        }

        if (deadlocked && level == 99) {
            *bytes = assets::disc::read_frontend_program(*iso, toc);
            return !bytes->empty();
        }

        const std::optional<assets::disc::LaterLevelPlace> place =
            assets::disc::find_later_level(toc, level, deadlocked);

        // The disc has no such level.
        if (!place) {
            return false;
        }

        *bytes = assets::disc::read_later_part(*iso, *place, assets::disc::LaterLevelPart::Program);
        return !bytes->empty();
    } catch (const std::exception& e) {
        log::warn("level {}'s program cannot be read from {}: {}", level, image.string(), e.what());
    }

    return false;
}
#endif

// A level's program straight from the player's image (<data>/iso_data/<game>/disc.iso, kept by the
// set-up), for the games whose disc layout is known. The image is opened once.
bool level_program_from_disc(int level, std::vector<std::uint8_t>* bytes, bool deadlocked) {
#ifdef OPENRAC_HAS_DISC
    // Going Commando reads its own disc layout.
    if (std::string(openrac_game.game) == "rac2") {
        return rac2_level_program(level, bytes);
    }

    // Up Your Arsenal's disc layout, which Deadlocked's follows.
    if (std::string(openrac_game.game) == "rac3" || deadlocked) {
        return later_level_program(level, bytes, deadlocked);
    }

    static std::optional<assets::disc::Disc> disc;
    static bool tried = false;

    // The disc is opened on the first call only, and a failure is not tried again.
    if (!tried) {
        tried = true;
        // The disc's files, read through their sector map (assets/disc/sector_map.h).
        const fs::path image = g_options.data / "iso_data" / openrac_game.game;

        // Only rac1's layout is known here; another game has no disc to read.
        if (std::string(openrac_game.game) == "rac1") {
            // A disc that does not open is warned about once.
            try {
                disc.emplace(assets::disc::Disc::open(image, assets::disc::rac1_layout()));
            } catch (const std::exception& e) {
                log::warn(
                    "the level programs cannot be read from {}: {}", image.string(), e.what()
                );
            }
        }
    }

    // There is no disc to read from.
    if (!disc) {
        return false;
    }

    // A level the disc cannot give is warned about and has no program.
    try {
        assets::disc::LevelFiles files = disc->level(static_cast<std::uint32_t>(level));

        // A level with no program of its own gives nothing.
        if (files.overlay) {
            *bytes = std::move(*files.overlay);
            return true;
        }
    } catch (const std::exception& e) {
        log::warn("level {}'s program cannot be read from the disc's files: {}", level, e.what());
    }
#else
    (void)level;
    (void)bytes;
    (void)deadlocked;
#endif

    return false;
}

}  // namespace

void load_level_program(int level) {
    crash::level_breadcrumb("level program load", level);
    char name[8];  // two digits and the end, with room to spare

    std::snprintf(name, sizeof(name), "%02d", level);
    const fs::path path =
        g_options.data / "decompiler_out" / openrac_game.game / "levels" / name / "overlay.bin";
    std::vector<std::uint8_t> bytes;

    // A cached program has the same record spacing as the one on the disc.
    const bool deadlocked = std::string(openrac_game.game) == "rac4";
    const auto layout = deadlocked ? OPENRAC_RECORD_WORDS : OPENRAC_RECORD_PACKED;

    // The decompiler's copy comes first; the disc is read only when it is missing.
    if (!runtime::read_file(path, &bytes) && !level_program_from_disc(level, &bytes, deadlocked)) {
        crash::level_breadcrumb("level program missing", level);
        log::error(
            "level {}'s program is in neither {} nor the disc's files: the functions levels share "
            "are not "
            "relocated, and the game will misbehave (the hero's heading ignores the camera)",
            level,
            path.string()
        );
        return;
    }

    log::verbose("level {}'s program: {} bytes", level, bytes.size());
    crash::level_breadcrumb("level program relocation", level);
    std::uint32_t entry = 0;

    // The program is a run of sections, each a 16-byte head (address, size, unused, entry) and its
    // bytes (assumed). It ends at the first section that does not fit or names another entry.
    for (std::size_t at = 0; at + 16 <= bytes.size();) {
        std::uint32_t head[4];

        std::memcpy(head, bytes.data() + at, sizeof(head));

        // The first section's entry is the program's.
        if (entry == 0) {
            entry = head[3];
        }

        // A section of another program, or one cut short, ends the run.
        if (head[3] != entry || at + 16 + head[1] > bytes.size()) {
            break;
        }

        openrac_guest_add_level_program(level, head[0], bytes.data() + at + 16, head[1]);
        at += sizeof(head) + head[1] + openrac_record_padding(layout, head[1]);
    }

    crash::level_breadcrumb("level program ready", level);
}

extern "C" void openrac_game_clear_level_programs(void) {
    openrac_guest_clear_level_programs();
}

#ifdef OPENRAC_FRONTEND
// NOLINTNEXTLINE(readability-function-size): per-game branches owned by P3-02; module passes do layout and comments only
int check_levels(const fs::path& levels, const fs::path& mods) {
    const bool rac1 = std::string(openrac_game.game) == "rac1";
    std::error_code ignored;

    // Older exports still load. Only a completed new extraction can receive its new check stamp.
    const bool lod_export =
        rac1
        && fs::is_regular_file(
            levels / std::format("levels-{}.json", scene::kRac1ManifestFormat), ignored
        );
    const int format = lod_export ? scene::kRac1ManifestFormat : scene::kManifestFormat;
    const fs::path stamp = levels / std::format("verified-{}.json", format);

    // A check of the levels alone starts with no stamp, so a failed check leaves none.
    if (mods.empty()) {
        fs::remove(stamp, ignored);
        fs::remove(levels / "verified.json", ignored);  // the stamp before formats were named
    }

    std::vector<int> ids;

    // rac1's levels are a fixed list: 0 to 18, then 98 and 99 (assumed).
    if (rac1) {
        // The 19 levels of the campaign (assumed).
        for (int i = 0; i < 19; ++i) {
            ids.push_back(i);
        }

        ids.push_back(98);
        ids.push_back(99);
    } else {
        // A later game's levels are what its disc has (extractor/extract.py port): every level
        // folder there. The export writes its stamp last, so a folder that is there is whole.
        for (const auto& entry : fs::directory_iterator(levels, ignored)) {
            int id = 0;
            const std::string name = entry.path().filename().string();

            // level_NN exactly: not a copy left beside it (level_05-old) or a hidden one.
            if (entry.is_directory() && std::sscanf(name.c_str(), "level_%d", &id) == 1
                && name == std::format("level_{:02d}", id)) {
                ids.push_back(id);
            }
        }

        std::sort(ids.begin(), ids.end());

        // A folder with no level in it was never filled from the disc.
        if (ids.empty()) {
            log::error("{} has no levels: read them from the disc first", levels.string());
            return 1;
        }
    }

    int bad = 0;
    int newer = 0;  // levels of a newer format than this game reads: the game is out of date

    // Each level is loaded as the window would load it, and every failure is counted.
    for (const int id : ids) {
        const fs::path dir = levels / std::format("level_{:02d}", id);
        scene::LevelData level;
        std::string error;

        // With --mods the level is loaded with its edited placements.
        const fs::path edited =
            mods.empty() ? fs::path{} : mods / std::format("level_{:02d}", id) / "placements.json";

        // A level that does not load is counted, and one too new for this game too.
        if (!scene::load_level(dir, level, error, {.edited = edited})) {
            log::error("level {:02d}: {}", id, error);
            ++bad;
            newer += error.find("newer than this program") != std::string::npos;
            continue;
        }

        // The flight world has only its ships' textures; every other one has ground to stand on.
        if (id != 98 && (level.vertices.empty() || level.models.empty())) {
            log::error(
                "level {:02d}: it has nothing to draw ({} models, {} vertices)",
                id,
                level.models.size(),
                level.vertices.size()
            );
            ++bad;
            continue;
        }

        // A level with missing textures cannot be drawn as the game draws it.
        if (level.missing_images > 0) {
            log::error("level {:02d}: {} of its textures are missing", id, level.missing_images);
            ++bad;
            continue;
        }

        log::info(
            "level {:02d}: {} models, {} vertices, {} textures",
            id,
            level.models.size(),
            level.vertices.size(),
            level.images.size()
        );

        // Mods that changed the level are said too.
        if (level.overridden_models > 0 || level.overridden_images > 0) {
            log::info(
                "level {:02d}: loaded {} modded model(s) and {} modded texture(s)",
                id,
                level.overridden_models,
                level.overridden_images
            );
        }
    }

    // Levels newer than the game mean the game, not the levels, needs building again.
    if (newer > 0) {
        log::error(
            "{} of {} levels in {} are of a newer format than this game reads: build the game "
            "again (the "
            "launcher's \"Build the game\"; tools/build_port.py)",
            newer,
            ids.size(),
            levels.string()
        );
        return 1;
    }

    // Any level that cannot be drawn fails the check, and no stamp is written.
    if (bad > 0) {
        // The levels need reading again, or the mod files need repairing.
        if (mods.empty()) {
            log::error(
                "{} of {} levels in {} cannot be drawn: read them from the disc again (the "
                "launcher's "
                "\"Get the levels ready\"; extractor/extract.py port --replace)",
                bad,
                ids.size(),
                levels.string()
            );
        } else {
            log::error(
                "{} of {} modded levels cannot be drawn from {}: repair or remove the named mod "
                "files",
                bad,
                ids.size(),
                mods.string()
            );
        }

        return 1;
    }

    // The stamp says every level can be drawn; a stamp that cannot be written fails the check.
    if (std::FILE* f = std::fopen(stamp.string().c_str(), "wb")) {
        const std::string text = std::format(
            "{{\"format\": {}, \"levels\": {}, \"program\": \"{}\"}}\n",
            format,
            ids.size(),
            program_name()
        );
        std::fwrite(text.data(), 1, text.size(), f);
        // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): the stamp's file, opened by the if above and closed here
        std::fclose(f);
    } else {
        log::error("cannot write {}", stamp.string());
        return 1;
    }

    // A modded check names the mods' folder rather than the stamp.
    if (mods.empty()) {
        log::info("all {} levels can be drawn: {}", ids.size(), stamp.string());
    } else {
        log::info(
            "all {} levels can be drawn with mod overrides from {}", ids.size(), mods.string()
        );
    }

    return 0;
}
#endif

}  // namespace openrac::program
