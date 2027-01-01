// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Reads borrowed types from the player's disc (mp_map_borrowed.h): from each one's own map, its
// first object there and its data in the level's core.

#include "game/rac3-pal/mp_map_borrowed.h"

#include <algorithm>
#include <format>
#include <optional>
#include <string>
#include <utility>

#include "assets/disc/later_level.h"
#include "assets/online_map/map_classes.h"
#include "game/common/program/options.h"
#include "game/common/program/program.h"
#include "game/rac3-pal/host/pal60_data.h"
#include "openrac/game_host.h"

namespace openrac::game::rac3 {
namespace {

namespace disc = assets::disc;
namespace online_map = assets::online_map;

using assets::u8;

// The most types one map can have: the size of the game's tables (host/mp_foreign_class.c).
constexpr std::size_t kMostClasses = 240;

// A type's data starts at a multiple of this in game memory.
constexpr std::size_t kClassAlign = 16;

// The disc's levels.
class Levels {
public:
    // Opens the disc's files, which the game itself runs from. Throws when they cannot be read.
    Levels()
        : m_iso(disc::IsoImage::open(program::g_options.data / "iso_data" / openrac_game.game)),
          m_toc(disc::read_later_toc(m_iso)) {}

    // Returns where level `level` is. Throws when the disc has none.
    [[nodiscard]] disc::LaterLevelPlace find(int level) const {
        const std::optional<disc::LaterLevelPlace> place = disc::find_later_level(m_toc, level);

        if (!place.has_value()) {
            assets::fail("the disc has no map {}", level);
        }

        return *place;
    }

    // Returns part `part` of the level at `place`.
    [[nodiscard]] std::vector<u8> part(
        const disc::LaterLevelPlace& place, disc::LaterLevelPart part
    ) const {
        return disc::read_later_part(m_iso, place, part);
    }

    // Returns the gameplay data of level `level` at `place`, with the numbers the game gives it.
    [[nodiscard]] std::vector<u8> gameplay(int level, const disc::LaterLevelPlace& place) const {
        std::vector<u8> out = disc::read_later_gameplay(m_iso, place);

        rac3_pal60_gameplay(out.data(), out.size(), level);

        return out;
    }

private:
    disc::IsoImage m_iso;
    std::vector<u8> m_toc;
};

// Reads the types of `types` that are from map `map` into their places in `out`. Returns an error's
// text, empty when all went well.
std::string read_types(
    const Levels& levels,
    int map,
    const std::vector<online_map::BorrowedType>& types,
    BorrowedData& out
) {
    const disc::LaterLevelPlace place = levels.find(map);
    const std::vector<u8> gameplay = levels.gameplay(map, place);
    const std::vector<u8> index = levels.part(place, disc::LaterLevelPart::CoreIndex);
    const std::vector<u8> data = levels.part(place, disc::LaterLevelPart::CoreData);

    for (std::size_t n = 0; n < types.size(); ++n) {
        const online_map::BorrowedType& type = types[n];

        // Another map's.
        if (type.map != map) {
            continue;
        }

        Result<online_map::Donor> donor = online_map::read_donor(gameplay, type.class_id);

        if (!donor.has_value()) {
            return std::format("type {} of map {}: {}", type.class_id, map, donor.error().message);
        }

        Result<std::vector<u8>> made = online_map::read_class({index, data}, type.class_id);

        if (!made.has_value()) {
            return std::format("type {} of map {}: {}", type.class_id, map, made.error().message);
        }

        out.donors[n] = std::move(*donor);
        out.classes[n] = {type.class_id, map, std::move(*made)};
    }

    return {};
}

// Returns why the game cannot register `classes` on map `base`, empty when it can.
std::string find_no_room(
    const Levels& levels, int base, const std::vector<BorrowedClass>& classes
) {
    const std::vector<u8> index = levels.part(levels.find(base), disc::LaterLevelPart::CoreIndex);
    const Result<std::vector<int>> own = online_map::read_classes(index);

    if (!own.has_value()) {
        return own.error().message;
    }

    std::size_t bytes = 0;

    for (const BorrowedClass& borrowed : classes) {
        // It would be there twice.
        if (std::ranges::find(*own, borrowed.id) != own->end()) {
            return std::format("map {} has type {} itself", base, borrowed.id);
        }

        bytes += (borrowed.data.size() + kClassAlign - 1) / kClassAlign * kClassAlign;
    }

    if (own->size() + classes.size() > kMostClasses || bytes > GUEST_PORT_LOW_SIZE) {
        return "it borrows more types of object than the game has room for";
    }

    return {};
}

}  // namespace

Result<BorrowedData> read_borrowed(const online_map::Borrowed& borrowed, int base) {
    // A disc that cannot be read throws.
    try {
        const Levels levels;
        BorrowedData out;
        std::vector<int> maps;

        out.donors.resize(borrowed.types.size());
        out.classes.resize(borrowed.types.size());

        for (const online_map::BorrowedType& type : borrowed.types) {
            // Each map is read once.
            if (std::ranges::find(maps, type.map) == maps.end()) {
                maps.push_back(type.map);
            }
        }

        for (const int map : maps) {
            const std::string wrong = read_types(levels, map, borrowed.types, out);

            if (!wrong.empty()) {
                return unexpected({wrong});
            }
        }

        const std::string wrong = find_no_room(levels, base, out.classes);

        if (!wrong.empty()) {
            return unexpected({wrong});
        }

        return out;
    } catch (const std::exception& error) {
        return unexpected({error.what()});
    }
}

}  // namespace openrac::game::rac3
