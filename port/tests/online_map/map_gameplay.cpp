// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A map's objects, areas and spawn points put into a small gameplay file made here.

#include "assets/online_map/map_gameplay.h"

#include <array>
#include <cmath>

#include "tests/check.h"
#include "tests/online_map/map_bytes.h"

using namespace openrac::assets;
using namespace openrac::assets::online_map;
using openrac::test::Bytes;

namespace {

// The parts of a gameplay file the changes touch (map_gameplay.cpp): the header's words.
constexpr std::size_t kHeaderBytes = 0xC0;
constexpr std::size_t kSettings = 0x00;
constexpr std::size_t kObjects = 0x4C;
constexpr std::size_t kGroups = 0x50;
constexpr std::size_t kLinks = 0x58;
constexpr std::size_t kBlocks = 0x5C;
constexpr std::size_t kBlockData = 0x60;
constexpr std::size_t kPointers = 0x64;
constexpr std::size_t kBoxes = 0x68;

// An object's record and the fields the tests look at.
constexpr std::size_t kTableHead = 0x10;
constexpr std::size_t kObjectBytes = 0x88;
constexpr std::size_t kSpawnId = 0x10;
constexpr std::size_t kClass = 0x28;
constexpr std::size_t kPlace = 0x40;
constexpr std::size_t kGroup = 0x58;
constexpr std::size_t kBlock = 0x68;

// The setup object's block: its size and where its spawn points start.
constexpr std::size_t kSetupBytes = 0x300;
constexpr std::size_t kSetupSpawns = 0x200;
constexpr s32 kSetupClass = 4202;

// The other objects' class, and how many bytes of settings each has.
constexpr s32 kCrate = 500;
constexpr std::size_t kCrateBytes = 0x10;

// Returns the base file: object 0 sets the map up, objects 1 to 4 are crates with a block each.
// Crate 2's block names object 3. Objects 1 and 2 are group 0. There are nine boxes.
std::vector<u8> base_file() {
    constexpr s32 kObjectCount = 5;
    constexpr s32 kBoxCount = 9;

    Bytes out;

    const auto section = [&out](std::size_t word) {
        out.align(kTableHead);
        out.put(word, static_cast<s32>(out.size()));
    };

    out.text("", kHeaderBytes);
    section(kSettings);
    out.text("", 0x40);
    section(kObjects);
    out.add(kObjectCount).text("", kTableHead - sizeof(s32));

    for (s32 n = 0; n < kObjectCount; ++n) {
        Bytes record;

        record.text("", kObjectBytes);
        record.put(kSpawnId, n);
        record.put(kClass, n == 0 ? kSetupClass : kCrate);
        record.put(kGroup, n == 1 || n == 2 ? 0 : -1);
        record.put(kBlock, n);
        out.all(record.get());
    }

    section(kGroups);
    out.add(s32{1}).add(s32{12}).text("", 8).add(s32{0}).add(u16{1}).add(u16{0x8002}).align(16);
    section(kLinks);
    out.add(s32{2}).add(s32{4}).add(s32{-1}).add(s32{-1});
    section(kPointers);
    out.add(s32{-1}).add(s32{-1}).align(16);
    section(kBlocks);
    out.add(s32{0}).add(static_cast<s32>(kSetupBytes));

    for (s32 n = 1; n < kObjectCount; ++n) {
        out.add(static_cast<s32>(kSetupBytes) + (n - 1) * static_cast<s32>(kCrateBytes));
        out.add(static_cast<s32>(kCrateBytes));
    }

    // Two entries more, as the table's room holds: a level's last ones are zeros too.
    out.align(kTableHead);
    section(kBlockData);

    // The setup names no object.
    Bytes setup;

    for (std::size_t n = 0; n < kSetupBytes / sizeof(s32); ++n) {
        setup.add(s32{-1});
    }

    out.all(setup.get());

    for (s32 n = 1; n < kObjectCount; ++n) {
        out.add(n * 100).add(n == 2 ? s32{3} : s32{0}).add(s32{0}).add(s32{0});
    }

    section(kBoxes);
    out.add(kBoxCount).text("", kTableHead - sizeof(s32)).text("", kBoxCount * 0x80);

    return out.get();
}

// Returns a map for that file which changes no object yet.
MapFile map_of_objects() {
    MapFile map;

    map.objects = Objects{5, {}, {}, {}};

    return map;
}

// Returns object `number` as the map would move it to `x`.
Object moved(u16 number, f32 x) {
    Object out;

    out.number = out.source = number;
    out.place = {x, 0.0f, 0.0f};

    return out;
}

// Returns where the section of header word `word` starts in `file`.
std::size_t start(const std::vector<u8>& file, std::size_t word) {
    return static_cast<std::size_t>(ByteView(file).read<s32>(word, "test"));
}

// Returns the value at `at` of object `number` in `file`.
template <typename T>
T of_object(const std::vector<u8>& file, std::size_t number, std::size_t at) {
    return ByteView(file)
        .read<T>(start(file, kObjects) + kTableHead + number * kObjectBytes + at, "test");
}

// Returns the number crate `number`'s block names (its second word).
s32 named_by(const std::vector<u8>& file, std::size_t number) {
    const auto block = static_cast<std::size_t>(of_object<s32>(file, number, kBlock));
    const s32 place = ByteView(file).read<s32>(start(file, kBlocks) + block * 8, "test");

    return ByteView(file)
        .read<s32>(start(file, kBlockData) + static_cast<std::size_t>(place) + sizeof(s32), "test");
}

// Objects move, go and come, and the links and the groups follow them.
void changes_objects() {
    MapFile map = map_of_objects();

    map.objects->deleted = {1};
    map.objects->changed = {moved(4, 7.0f)};
    map.objects->added = {moved(2, 9.0f)};
    map.objects->added[0].group = 0;

    const openrac::Result<std::vector<u8>> made = apply_gameplay(map, base_file());

    CHECK(made.has_value());

    // The checks below read the file.
    if (!made.has_value()) {
        std::fprintf(stderr, "%s\n", made.error().message.c_str());
        return;
    }

    CHECK(ByteView(*made).read<s32>(start(*made, kObjects), "test") == 5);
    // Object 4 is number 3 now, and the new one number 4.
    CHECK(of_object<f32>(*made, 3, kPlace) == 7.0f);
    CHECK(of_object<f32>(*made, 4, kPlace) == 9.0f && of_object<s32>(*made, 4, kClass) == kCrate);
    CHECK(of_object<s32>(*made, 4, kSpawnId) == 5);
    // The copy has a block of its own, and both blocks name object 3 by its new number.
    CHECK(of_object<s32>(*made, 4, kBlock) != of_object<s32>(*made, 1, kBlock));
    CHECK(named_by(*made, 1) == 2 && named_by(*made, 4) == 2);

    // The group: object 2, now 1, and the new one, which ends it.
    const std::size_t members = start(*made, kGroups) + kTableHead + sizeof(s32);

    CHECK(ByteView(*made).read<u16>(members, "test") == 1);
    CHECK(ByteView(*made).read<u16>(members + 2, "test") == 0x8004);
}

// What would lead the game to something that is not there refuses the map.
void refuses_objects() {
    const std::vector<u8> base = base_file();
    MapFile map = map_of_objects();

    CHECK(apply_gameplay(map, base).has_value());

    // Object 2's block names object 3.
    map.objects->deleted = {3};
    CHECK(!apply_gameplay(map, base).has_value());

    // The setup object stays, and is not copied.
    map.objects->deleted = {0};
    CHECK(!apply_gameplay(map, base).has_value());
    map.objects->deleted = {};
    map.objects->added = {moved(0, 1.0f)};
    CHECK(!apply_gameplay(map, base).has_value());

    // A light and a group the base map does not have.
    map.objects->added = {moved(1, 1.0f)};
    map.objects->added[0].light = 63;
    CHECK(!apply_gameplay(map, base).has_value());
    map.objects->added[0].light = 0;
    map.objects->added[0].group = 1;
    CHECK(!apply_gameplay(map, base).has_value());

    // Another base map.
    map = map_of_objects();
    map.objects->base_count = 6;
    CHECK(!apply_gameplay(map, base).has_value());
}

// Areas and spawn points.
void changes_areas() {
    const std::vector<u8> base = base_file();
    MapFile map;
    Area box;

    box.number = kNoArea;
    box.axes = {2.0f, 0.0f, 0.0f, 0.0f, 4.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    box.centre = {5.0f, 6.0f, 7.0f};
    map.areas = Areas{{}, {box}};
    map.spawns = {1, 2, 3, 4, 5, 6, 7, 9};

    const openrac::Result<std::vector<u8>> made = apply_gameplay(map, base);

    CHECK(made.has_value());

    // The checks below read the file.
    if (made.has_value()) {
        const std::size_t added = start(*made, kBoxes) + kTableHead + 9 * 0x80;
        const std::size_t spawns = start(*made, kBlockData) + kSetupSpawns;

        CHECK(ByteView(*made).read<s32>(start(*made, kBoxes), "test") == 10);
        CHECK(ByteView(*made).read<f32>(added + 0x30, "test") == 5.0f);
        // The inverse has half of the first axis.
        CHECK(ByteView(*made).read<f32>(added + 0x40, "test") == 0.5f);
        CHECK(ByteView(*made).read<s32>(spawns + 7 * sizeof(s32), "test") == 9);
        CHECK(ByteView(*made).read<s32>(spawns + 8 * sizeof(s32), "test") == -1);
    }

    // A box that is not there, and one without a size.
    map.spawns[7] = 10;
    CHECK(!apply_gameplay(map, base).has_value());
    map.spawns[7] = 9;
    map.areas->added[0].axes[0] = 0.0f;
    CHECK(!apply_gameplay(map, base).has_value());
}

// The types on the other map: one whose settings name a box, one whose settings name an object, and
// one whose settings name nothing.
constexpr u16 kJumpPad = 4292;
constexpr u16 kTied = 600;
constexpr u16 kPlain = 700;

// Returns another map's file: object 1 is a jump pad beside box 2, object 2 is tied to object 3,
// which is plain.
std::vector<u8> other_file() {
    std::vector<u8> out = base_file();

    const auto put = [&out](std::size_t at, auto value) {
        std::memcpy(out.data() + at, &value, sizeof value);
    };
    const std::size_t objects = start(out, kObjects) + kTableHead;
    const std::size_t box = start(out, kBoxes) + kTableHead + 2 * 0x80;

    put(objects + kObjectBytes + kClass, s32{kJumpPad});
    put(objects + 2 * kObjectBytes + kClass, s32{kTied});
    put(objects + 3 * kObjectBytes + kClass, s32{kPlain});
    put(objects + kObjectBytes + kPlace, std::array<f32, 3>{10.0f, 0.0f, 0.0f});
    put(start(out, kBlockData) + kSetupBytes, s32{2});
    put(box, std::array<f32, 3>{2.0f, 0.0f, 0.0f});
    put(box + 0x10, std::array<f32, 3>{0.0f, 4.0f, 0.0f});
    put(box + 0x20, std::array<f32, 3>{0.0f, 0.0f, 1.0f});
    put(box + 0x30, std::array<f32, 3>{13.0f, 0.0f, 1.0f});

    return out;
}

// Returns a map that borrows a jump pad at `x`, turned a quarter.
MapFile map_of_a_jump_pad(f32 x) {
    constexpr f32 kQuarter = 1.5707964f;

    MapFile map;
    BorrowedObject pad;

    pad.values.place = {x, 5.0f, 0.0f};
    pad.values.turn = {0.0f, 0.0f, kQuarter};
    map.borrowed = Borrowed{{{44, kJumpPad}}, {pad}};

    return map;
}

// Whether `a` and `b` are the same but for the rounding of a turn.
bool near(f32 a, f32 b) {
    return std::abs(a - b) < 1.0e-5f;
}

// An object of another map comes with its settings, and the box they name comes beside it.
void borrows_objects() {
    const openrac::Result<Donor> pad = read_donor(other_file(), kJumpPad);

    CHECK(pad.has_value());

    // The checks below read them.
    if (!pad.has_value()) {
        std::fprintf(stderr, "%s\n", pad.error().message.c_str());
        return;
    }

    CHECK(pad->settings.size() == kCrateBytes && pad->areas.size() == 1);

    const openrac::Result<std::vector<u8>> made =
        apply_gameplay(map_of_a_jump_pad(50.0f), base_file(), {&*pad, 1});

    CHECK(made.has_value());

    if (!made.has_value()) {
        std::fprintf(stderr, "%s\n", made.error().message.c_str());
        return;
    }

    CHECK(ByteView(*made).read<s32>(start(*made, kObjects), "test") == 6);
    CHECK(of_object<s32>(*made, 5, kClass) == kJumpPad && of_object<s32>(*made, 5, kGroup) == -1);
    CHECK(of_object<f32>(*made, 5, kPlace) == 50.0f && of_object<s32>(*made, 5, kSpawnId) == 5);

    // Its own block names the new box, the tenth. The box stood 3 along and 1 above the pad.
    const auto block = static_cast<std::size_t>(of_object<s32>(*made, 5, kBlock));
    const s32 place = ByteView(*made).read<s32>(start(*made, kBlocks) + block * 8, "test");
    const std::size_t box = start(*made, kBoxes) + kTableHead + 9 * 0x80;

    CHECK(
        ByteView(*made)
            .read<s32>(start(*made, kBlockData) + static_cast<std::size_t>(place), "test")
        == 9
    );
    CHECK(ByteView(*made).read<s32>(start(*made, kBoxes), "test") == 10);
    CHECK(near(ByteView(*made).read<f32>(box + 0x30, "test"), 50.0f));
    CHECK(near(ByteView(*made).read<f32>(box + 0x34, "test"), 8.0f));
    CHECK(near(ByteView(*made).read<f32>(box + 0x38, "test"), 1.0f));
    CHECK(near(ByteView(*made).read<f32>(box + 0x04, "test"), 2.0f));

    // The map's own objects stay as they are.
    CHECK(named_by(*made, 2) == 3 && of_object<s32>(*made, 4, kClass) == kCrate);
}

// What cannot be borrowed is refused.
void refuses_borrowed_objects() {
    // Its settings name another object of its map, and no such type.
    CHECK(!read_donor(other_file(), kTied).has_value());
    CHECK(!read_donor(other_file(), 701).has_value());

    const openrac::Result<Donor> plain = read_donor(other_file(), kPlain);

    CHECK(plain.has_value() && plain->areas.empty());

    // A map whose types were not read, and a light the base map does not have.
    MapFile map = map_of_a_jump_pad(1.0f);

    CHECK(!apply_gameplay(map, base_file()).has_value());
    map.borrowed->objects[0].values.light = 63;
    CHECK(!apply_gameplay(map, base_file(), {&*plain, 1}).has_value());
}

// Another map's file with a wrong word in it is refused, not followed.
void survives_a_wrong_donor() {
    const std::vector<u8> good = other_file();
    const MapFile map = map_of_a_jump_pad(1.0f);

    for (std::size_t at = 0; at + sizeof(s32) <= good.size(); at += sizeof(s32)) {
        for (const s32 value : {s32{-1}, s32{0x7FFF'FFFF}, s32{0x0001'0000}}) {
            std::vector<u8> bad = good;

            std::memcpy(bad.data() + at, &value, sizeof value);
            const openrac::Result<Donor> donor = read_donor(bad, kJumpPad);

            CHECK(
                !donor.has_value() || !apply_gameplay(map, base_file(), {&*donor, 1}).has_value()
                || donor->record.size() == kObjectBytes
            );
        }
    }
}

// A base file with a wrong word in it is refused, not followed.
void survives_a_wrong_base() {
    MapFile map = map_of_objects();

    map.objects->added = {moved(2, 9.0f)};

    const std::vector<u8> good = base_file();

    for (std::size_t at = 0; at + sizeof(s32) <= good.size(); at += sizeof(s32)) {
        for (const s32 value : {s32{-1}, s32{0x7FFF'FFFF}, s32{0x0001'0000}}) {
            std::vector<u8> bad = good;

            std::memcpy(bad.data() + at, &value, sizeof value);
            const openrac::Result<std::vector<u8>> made = apply_gameplay(map, bad);

            CHECK(!made.has_value() || made->size() <= kLargestGameplay);
        }
    }
}

}  // namespace

int main() {
    changes_objects();
    refuses_objects();
    changes_areas();
    borrows_objects();
    refuses_borrowed_objects();
    survives_a_wrong_donor();
    survives_a_wrong_base();

    return openrac::test::result();
}
