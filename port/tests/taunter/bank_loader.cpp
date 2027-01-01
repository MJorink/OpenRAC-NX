// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The game's banks (taunter/control/bank_loader.h): from memory, from the disc, with a pack's sounds in place of their
// own, with a pack whose files are damaged or gone, with one switched on and off, and out of save states made with it on
// or off. What each sounds like is compared with the bank as it is without a pack. The disc and the packs are made up.

#include "taunter/control/bank_loader.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <numeric>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "taunter/api/engine.h"
#include "taunter/control/registry.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/stand_in_mixer.h"

using namespace openrac;
using namespace openrac::taunter;
using test::sounds::ScriptSound;

namespace {

// ---- The program around it ----

// The disc's bytes; empty for none. One thread's, as all of these.
std::vector<std::uint8_t> g_disc;
// The mods folder; empty for none.
std::string g_mods;
// Its generation, which changes with it.
unsigned g_mods_generation = 0;

// Returns that program.
Host host() {
    return {
        .disc_available = [] { return !g_disc.empty(); },
        .read_disc =
            [](std::uint64_t at, void* dst, std::size_t size) {
                // Not all there.
                if (at > g_disc.size() || size > g_disc.size() - at) {
                    return false;
                }

                std::memcpy(dst, g_disc.data() + at, size);

                return true;
            },
        .read_disc_some = [](std::uint64_t, void*, std::size_t) { return std::size_t{0}; },
        .mods_dir = [] { return g_mods.empty() ? nullptr : g_mods.c_str(); },
        .mods_generation = [] { return g_mods_generation; },
    };
}

// Points it at the mods folder `folder`; none for an empty name.
void use_mods(const std::filesystem::path& folder) {
    g_mods = folder.string();
    ++g_mods_generation;
}

// ---- The core ----

// The loader with what plays its banks.
class Core {
public:
    // Loads the bank at the start of `bytes`. Returns its handle, 0 when it is refused.
    std::uint32_t load(std::span<const std::uint8_t> bytes) { return add(m_loader.load(bytes)); }

    // Loads a bank from the disc. Returns its handle, 0 when it is refused.
    std::uint32_t load_from_disc(std::uint32_t sector, std::uint32_t offset) {
        return add(m_loader.load_from_disc(sector, offset));
    }

    // Unloads a bank.
    void unload(std::uint32_t bank) { m_registry.unload_bank(bank); }

    // Plays sound `sound` of `bank` for a quarter of a second, stops it, and lets it end. Returns what was heard.
    std::vector<float> hear(std::uint32_t bank, std::int32_t sound);

    // Returns a save state.
    std::vector<std::uint8_t> save() {
        std::vector<std::uint8_t> state(kSnapshotBytes);

        CHECK(m_registry.save_snapshot(state));

        return state;
    }

    // Loads a save state. Returns whether it was taken.
    bool load_state(std::span<const std::uint8_t> state) {
        return m_registry.load_snapshot(state, [this](std::span<const std::uint8_t> file) {
            return m_loader.load(file);
        });
    }

private:
    // Hands a loaded bank to the registry. Returns its handle, or 0 for none.
    std::uint32_t add(std::unique_ptr<LoadedBank> bank) {
        return bank != nullptr ? m_registry.add_bank(std::move(bank)) : 0;
    }

    CommandLanes m_lanes;                           // From m_registry to m_mixer.
    EventQueue m_events;                            // And back.
    test::StandInMixer m_mixer{m_lanes, m_events};  // The mixer.
    Registry m_registry{m_lanes, m_events};         // The answers.
    BankLoader m_loader{host()};                    // The banks.
};

std::vector<float> Core::hear(std::uint32_t bank, std::int32_t sound) {
    const std::uint32_t handle = m_registry.play(bank, sound, {0x400, -1, 0, 0});
    // A quarter of a second, and as much after the stop.
    std::vector<float> heard(std::size_t{2} * 24'000);

    CHECK(handle != 0);

    // The two halves.
    for (const std::size_t half : {std::size_t{0}, heard.size() / 2}) {
        m_mixer.render(std::span(heard).subspan(half, heard.size() / 2));
        m_registry.stop(handle);
    }

    CHECK(!m_registry.playing(handle));

    return heard;
}

// ---- Made-up banks and packs ----

// A tone of the bank's `sample` that plays until it is stopped, or that ends with its sample.
assets::Grain tone(std::uint32_t sample, std::int32_t delay = 0) {
    return test::sounds::tone_grain(
        {.priority = 64,
         .volume = 100,
         .center_note = -60,
         .adsr1 = 0x000F,
         .adsr2 = 0x1FC0,
         .sample_offset = sample},
        delay
    );
}

// The sounds of the bank below, by what a pack does with each.
enum : std::int32_t {
    kLooping,   // One tone that loops.
    kOnce,      // One that plays once.
    kTogether,  // Two that start together: the new sample plays once, not over itself.
    kPicked,    // One of three: all of them play the new sample.
    kMixed,  // A tone that plays once and one that loops: the new one takes the place of the first.
    kNever,  // A sound no pack replaces.
    kSounds,
};

// Returns a bank of those sounds, each unlike any other, so that each has a key of its own.
std::vector<std::uint8_t> make_test_bank() {
    using assets::GrainType;
    using test::sounds::kLoopingSample;
    using test::sounds::kOnceSample;
    std::vector<ScriptSound> sounds(kSounds);

    sounds[kLooping].grains = {tone(kLoopingSample)};
    sounds[kOnce].grains = {tone(kOnceSample)};
    sounds[kTogether].grains = {tone(kOnceSample), tone(kOnceSample)};
    sounds[kPicked].grains = {
        test::sounds::control_grain(GrainType::RandPlay, {3, 1}),
        tone(kOnceSample),
        tone(kOnceSample, 1),
        tone(kOnceSample, 2),
    };
    sounds[kMixed].grains = {tone(kOnceSample), tone(kLoopingSample, 10)};
    sounds[kNever].grains = {tone(kLoopingSample, 3)};

    return test::sounds::make_script_bank(sounds);
}

// A mods folder with a pack, deleted with this.
class Pack {
public:
    // Makes an empty one that no other test has.
    Pack()
        : m_folder(
              std::filesystem::temp_directory_path()
              / std::format(
                  "openrac_pack_{}", std::chrono::steady_clock::now().time_since_epoch().count()
              )
          ) {
        std::filesystem::create_directories(m_folder / "audio");
    }

    ~Pack() {
        std::error_code ignored;

        std::filesystem::remove_all(m_folder, ignored);
    }

    Pack(const Pack&) = delete;
    Pack& operator=(const Pack&) = delete;

    // Returns the mods folder.
    [[nodiscard]] const std::filesystem::path& folder() const { return m_folder; }

    // Returns the file that replaces sound `sound` of `bank`.
    [[nodiscard]] std::filesystem::path file(
        std::span<const std::uint8_t> bank, std::int32_t sound
    ) const {
        const audio::SoundKey key =
            audio::sound_key(assets::parse_sound_bank(bank), static_cast<std::size_t>(sound));

        return m_folder / "audio" / std::format("{:016x}.wav", key);
    }

    // Puts `bytes` in the place of sound `sound` of `bank`.
    void put(
        std::span<const std::uint8_t> bank, std::int32_t sound, std::span<const std::uint8_t> bytes
    ) const {
        std::ofstream out(file(bank, sound), std::ios::binary);

        out.write(reinterpret_cast<const char*>(bytes.data()), std::ssize(bytes));
        CHECK(out.good());
    }

private:
    std::filesystem::path m_folder;  // The mods folder.
};

// Returns a WAV of a tone of `hertz`, a tenth of a second at a rate that has to be converted.
std::vector<std::uint8_t> new_sound(double hertz) {
    return test::sounds::make_wav(32'000, test::sounds::sine(hertz, 32'000, 3200, 0.5));
}

// What every sound of a bank sounds like.
using Sounds = std::array<std::vector<float>, kSounds>;

// Plays every sound of `bank` but kPicked, whose pick is another each time; that one's is left empty.
Sounds hear_all(Core& core, std::uint32_t bank) {
    Sounds sounds;

    for (std::int32_t sound = 0; sound < kSounds; ++sound) {
        std::vector<float> heard = core.hear(bank, sound);

        if (sound != kPicked) {
            sounds[static_cast<std::size_t>(sound)] = std::move(heard);
        }
    }

    return sounds;
}

// ---- The tests ----

// Checks banks in memory: with all of the game's memory behind them, and what is none.
void from_memory(Core& core) {
    std::vector<std::uint8_t> memory = make_test_bank();
    const std::size_t size = memory.size();

    memory.resize(size + 100'000, 0xAB);
    const std::uint32_t bank = core.load(memory);

    CHECK(bank != 0);
    const Sounds whole = hear_all(core, bank);
    // A save state holds the file and nothing of what is behind it.
    const std::vector<std::uint8_t> state = core.save();
    const std::uint8_t behind[]{0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB, 0xAB};

    CHECK(std::ranges::search(state, behind).empty());
    // From the file alone it is the same.
    const std::uint32_t alone = core.load(std::span(memory).first(size));

    CHECK(hear_all(core, alone) == whole && !std::ranges::all_of(whole[kLooping], [](float s) {
              return s == 0.0f;
          }));
    core.unload(alone);
    core.unload(bank);

    // Cut short in its samples, in its head, and nothing at all.
    CHECK(core.load(std::span(memory).first(size - 1)) == 0);
    CHECK(core.load(std::span(memory).first(20)) == 0);
    CHECK(core.load(std::span(memory).first(4)) == 0);
    CHECK(core.load({}) == 0);
    // No parts; more than there are; a tag that is none.
    memory[4] = 0;
    CHECK(core.load(memory) == 0);
    memory[4] = 200;
    CHECK(core.load(memory) == 0);
    memory[4] = 2;
    memory[24] = 'X';
    CHECK(core.load(memory) == 0);
}

// Checks banks on the disc: anywhere in it, past its end, none there, and no disc.
void from_the_disc(Core& core) {
    const std::vector<std::uint8_t> file = make_test_bank();
    // Sector 3, and 100 bytes on; then again at the disc's very end.
    constexpr std::uint32_t kSector = 3;
    constexpr std::uint32_t kOffset = 100;

    g_disc.assign(std::size_t{40} * 2048, 0);
    std::ranges::copy(file, g_disc.begin() + kSector * 2048 + kOffset);
    std::ranges::copy(file, g_disc.end() - std::ssize(file));
    const std::uint32_t bank = core.load_from_disc(kSector, kOffset);

    CHECK(bank != 0);
    const Sounds sounds = hear_all(core, bank);
    const auto last = static_cast<std::uint32_t>(g_disc.size() - file.size());
    const std::uint32_t at_the_end = core.load_from_disc(last / 2048, last % 2048);

    CHECK(at_the_end != 0);
    // As the same file from memory.
    const std::uint32_t loaded = core.load(file);

    CHECK(hear_all(core, at_the_end) == sounds && hear_all(core, loaded) == sounds);
    core.unload(loaded);
    CHECK(core.load_from_disc(kSector, 0) == 0);
    CHECK(core.load_from_disc(1000, 0) == 0);
    // The disc ends before the bank does.
    g_disc.resize(g_disc.size() - 1);
    CHECK(core.load_from_disc(last / 2048, last % 2048) == 0);
    g_disc.clear();
    CHECK(core.load_from_disc(kSector, kOffset) == 0);
    core.unload(bank);
    core.unload(at_the_end);
}

// Checks a pack over every sound but one, and what is left of it when some of its files cannot be used.
void with_a_pack(Core& core) {
    const std::vector<std::uint8_t> file = make_test_bank();
    const Pack pack;
    const std::uint32_t plain = core.load(file);
    const Sounds own = hear_all(core, plain);

    // A tone of its own for each.
    for (std::int32_t sound = 0; sound < kNever; ++sound) {
        pack.put(file, sound, new_sound(300.0 + 100.0 * sound));
    }

    use_mods(pack.folder());
    const std::uint32_t packed = core.load(file);
    const Sounds replaced = hear_all(core, packed);

    // All but the last sound otherwise, and the bank loaded before stays as it was.
    for (std::size_t sound = 0; sound < kSounds; ++sound) {
        CHECK((replaced[sound] != own[sound]) == (sound != kNever && sound != kPicked));
    }

    // Whichever is picked, the new one is another by its loudness.
    const float before = std::ranges::max(core.hear(plain, kPicked));

    CHECK(std::abs(std::ranges::max(core.hear(packed, kPicked)) / before - 1.0f) > 0.1f);

    CHECK(core.hear(plain, kLooping) == own[kLooping]);

    // One file is no sound, one is cut short, one is empty, and one is gone once the folder was read.
    std::vector<std::uint8_t> cut = new_sound(300.0);

    cut.resize(30);
    pack.put(file, kLooping, std::vector<std::uint8_t>{'n', 'o'});
    pack.put(file, kOnce, cut);
    pack.put(file, kTogether, {});
    use_mods(pack.folder());

    // Another bank is loaded first, so that the folder is read while the file is there.
    const std::vector<ScriptSound> other{{.grains = {tone(test::sounds::kOnceSample, 7)}}};
    const std::uint32_t first = core.load(test::sounds::make_script_bank(other));

    CHECK(first != 0);
    std::filesystem::remove(pack.file(file, kPicked));
    const std::uint32_t damaged = core.load(file);
    const Sounds left = hear_all(core, damaged);

    // Each of the four is the game's own again, and the fifth is the pack's still.
    CHECK(left[kLooping] == own[kLooping] && left[kOnce] == own[kOnce]);
    CHECK(left[kTogether] == own[kTogether]);
    CHECK(std::abs(std::ranges::max(core.hear(damaged, kPicked)) / before - 1.0f) < 0.01f);
    CHECK(left[kMixed] == replaced[kMixed] && left[kNever] == own[kNever]);
    use_mods({});
}

// Checks a pack switched off and on as the game plays: it counts for the banks loaded from then on.
void a_pack_switched(Core& core) {
    const std::vector<std::uint8_t> file = make_test_bank();
    const Pack pack;

    pack.put(file, kOnce, new_sound(440.0));
    const std::uint32_t off = core.load(file);

    use_mods(pack.folder());
    const std::uint32_t on = core.load(file);

    use_mods({});
    const std::uint32_t off_again = core.load(file);
    const std::vector<float> own = core.hear(off, kOnce);

    CHECK(core.hear(on, kOnce) != own);
    CHECK(core.hear(off_again, kOnce) == own);
    // The new files count with a new generation of the folder alone, not when they are there.
    use_mods(pack.folder());
    const std::vector<float> before = core.hear(core.load(file), kOnce);

    pack.put(file, kOnce, new_sound(880.0));
    CHECK(core.hear(core.load(file), kOnce) == before);
    use_mods(pack.folder());
    CHECK(core.hear(core.load(file), kOnce) != before);
    use_mods({});
}

// Checks save states: made with the pack on or off, loaded with it on or off, the bank has the sounds of
// the moment it is loaded in, and the state itself is the same.
void a_pack_and_a_save_state(Core& core) {
    const std::vector<std::uint8_t> file = make_test_bank();
    const Pack pack;

    pack.put(file, kOnce, new_sound(440.0));
    const std::uint32_t bank = core.load(file);
    const std::vector<std::uint8_t> made_off = core.save();
    const std::vector<float> own = core.hear(bank, kOnce);

    use_mods(pack.folder());
    CHECK(core.load_state(made_off));
    const std::vector<float> replaced = core.hear(bank, kOnce);
    // The state again, now with the pack's sounds in the banks: the game's own file is in it.
    CHECK(core.load_state(made_off));
    const std::vector<std::uint8_t> made_on = core.save();

    CHECK(replaced != own && made_on == made_off);
    use_mods({});
    CHECK(core.load_state(made_on));
    CHECK(core.hear(bank, kOnce) == own);
    // The next bank's handle is the state's.
    CHECK(core.load(file) == bank + 1);
}

// Checks a bank with a tone that points into the middle of a frame of the samples: it is refused, with
// a pack on as without.
void a_tone_that_points_nowhere(Core& core) {
    const Pack pack;
    const std::vector<ScriptSound> sounds{{.grains = {tone(3)}}};
    const std::vector<std::uint8_t> file = test::sounds::make_script_bank(sounds);

    CHECK(core.load(file) == 0);
    pack.put(make_test_bank(), kOnce, new_sound(440.0));
    use_mods(pack.folder());
    CHECK(core.load(file) == 0);
    use_mods({});
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    const auto core = std::make_unique<Core>();

    from_memory(*core);
    from_the_disc(*core);
    with_a_pack(*core);
    a_pack_switched(*core);
    a_pack_and_a_save_state(*core);
    a_tone_that_points_nowhere(*core);

    return test::result();
}
