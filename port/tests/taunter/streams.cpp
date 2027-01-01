// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The recordings (taunter/streams/, taunter/control/recordings.h): read in pieces they are the same as decoded whole; a
// made-up game gets the answers and hears the mix it always got (record.h); and one that is not read in time fades out,
// waits, and goes on where it was.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "taunter/control/playing_engine.h"
#include "taunter/formats/adpcm.h"
#include "taunter/streams/stream_voice.h"
#include "taunter/streams/track.h"
#include "tests/check.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/record.h"
#include "tests/taunter/whole_core.h"

using namespace openrac;
using namespace openrac::taunter;

namespace {

// ---- In pieces ----

// Returns `frames` frames of `track`, stereo, read as they come; fewer when it fails.
std::vector<std::int16_t> read_all(Track& track, std::size_t frames, std::mt19937& random) {
    const Host host = test::disc_host();
    std::vector<std::int16_t> read(frames * 2);
    std::int64_t at = 0;

    // The worker's part, then the mixer's.
    while (at < static_cast<std::int64_t>(frames)) {
        track.work(host);

        if (track.state() == TrackState::Failed) {
            return {};
        }

        // Any number of what is there.
        const std::int64_t there =
            std::min(track.ring().written(), static_cast<std::int64_t>(frames)) - at;
        const std::int64_t count = there > 0 ? 1 + static_cast<std::int64_t>(random()) % there : 0;

        track.ring().copy(at, count, &read[static_cast<std::size_t>(at) * 2]);
        at += count;
        track.ring().let_go(at);
    }

    return read;
}

// Returns `right` and `left`, a frame of each after the other; `right` where there is no `left`.
std::vector<std::int16_t> both_sides(
    std::span<const std::int16_t> right, std::span<const std::int16_t> left
) {
    std::vector<std::int16_t> both;

    // The left side is first.
    for (std::size_t n = 0; n < right.size(); ++n) {
        both.push_back(n < left.size() ? left[n] : right[n]);
        both.push_back(right[n]);
    }

    return both;
}

// Checks recordings of many lengths: alone, in a pair whose sides are not equally long, and again and
// again.
void pieces_are_the_whole() {
    std::mt19937 random{1};

    // From a single block to more than the ring holds.
    for (const std::size_t blocks : {1u, 2u, 157u, 158u, 255u, 256u, 257u, 2340u, 2341u, 6000u}) {
        const std::vector<std::uint8_t> body = test::noise_blocks(blocks, random);
        const std::vector<std::uint8_t> other = test::noise_blocks(blocks * 2 / 3 + 1, random);
        const TrackFile right{.sector = test::put_vag(body, 44'100), .replacement = {}};
        const TrackFile left{.sector = test::put_vag(other, 44'100), .replacement = {}};
        const std::vector<std::int16_t> whole = assets::decode_adpcm(body);
        Track mono(right, {}, false);
        Track pair(right, left, false);
        Track loop(right, {}, true);

        CHECK(read_all(mono, whole.size(), random) == both_sides(whole, {}));
        CHECK(mono.frames() == static_cast<std::int64_t>(whole.size()) && mono.rate() == 44'100);
        CHECK(
            read_all(pair, whole.size(), random) == both_sides(whole, assets::decode_adpcm(other))
        );
        std::vector<std::int16_t> again;

        // Two times and a bit.
        for (std::size_t n = 0; n < whole.size() * 5 / 2; ++n) {
            again.push_back(whole[n % whole.size()]);
        }

        CHECK(read_all(loop, again.size(), random) == both_sides(again, {}));
    }
}

// Writes a WAV file of `samples` in `channels` channels to `path`.
void write_wav(
    const std::filesystem::path& path, std::span<const std::int16_t> samples, std::uint8_t channels
) {
    std::vector<std::uint8_t> file = test::sounds::make_wav(22'050, samples);

    // The maker's are mono: the channels, the bytes a second and those of a frame.
    file[22] = channels;
    file[28] = static_cast<std::uint8_t>(22'050 * 2 * channels & 0xFF);
    file[29] = static_cast<std::uint8_t>(22'050 * 2 * channels >> 8 & 0xFF);
    file[30] = static_cast<std::uint8_t>(22'050 * 2 * channels >> 16);
    file[32] = static_cast<std::uint8_t>(2 * channels);
    std::ofstream(path, std::ios::binary)
        .write(
            reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size())
        );
}

// Checks a pack's files in place of recordings: mono, stereo, on one side of a pair; and one that is
// damaged, which leaves the game's own.
void a_pack_replaces_a_recording() {
    std::mt19937 random{2};
    const std::filesystem::path folder = std::filesystem::temp_directory_path();
    const std::filesystem::path path =
        folder / ("openrac_streams_" + std::to_string(std::random_device{}()) + ".wav");
    const std::vector<std::uint8_t> body = test::noise_blocks(300, random);
    const std::vector<std::int16_t> whole = assets::decode_adpcm(body);
    std::vector<std::int16_t> samples(40'000);

    std::ranges::generate(samples, [&] { return static_cast<std::int16_t>(random()); });
    const std::uint32_t sector = test::put_vag(body, 44'100);
    TrackFile file{.sector = sector, .replacement = path};

    write_wav(path, samples, 1);
    read_pack_header(file);
    CHECK(file.channels == 1 && file.rate == 22'050 && file.frames == 40'000);
    {
        Track mono(file, {}, false);
        // Its first channel is the left side of the game's own recording.
        Track side({.sector = sector, .replacement = {}}, file, false);

        CHECK(read_all(mono, 40'000, random) == both_sides(samples, {}));
        CHECK(mono.rate() == 22'050);
        CHECK(read_all(side, whole.size(), random) == both_sides(whole, samples));
        CHECK(side.rate() == 44'100);
    }

    write_wav(path, samples, 2);
    read_pack_header(file);
    CHECK(file.channels == 2 && file.frames == 20'000);
    {
        Track stereo(file, {}, false);

        CHECK(read_all(stereo, 20'000, random) == samples);
    }

    // Damaged after its header was read.
    std::ofstream(path, std::ios::binary) << "not a sound";
    Track own(file, {}, false);

    CHECK(read_all(own, whole.size(), random) == both_sides(whole, {}));
    CHECK(own.rate() == 44'100);
    std::filesystem::remove(path);
}

// Checks what is no recording, and a disc that ends too soon.
void what_cannot_be_read_fails() {
    std::mt19937 random{3};
    const std::uint32_t nothing = test::put_vag({}, 44'100);
    Track empty({.sector = nothing, .replacement = {}}, {}, false);
    Track none({.sector = 1'000'000, .replacement = {}}, {}, false);
    const std::uint32_t cut = test::put_vag(test::noise_blocks(1000, random), 44'100);

    CHECK(read_all(empty, 1, random).empty());
    CHECK(read_all(none, 1, random).empty());
    test::disc_bytes.resize(test::disc_bytes.size() - 8192);
    Track short_of({.sector = cut, .replacement = {}}, {}, false);

    CHECK(read_all(short_of, 1, random).empty());
}

// ---- Seams ----

// Plays `tracks` one after the other, the last again and again when it loops, with the Clean filter in
// blocks of any length. Returns `frames` frames.
std::vector<float> play_through(
    std::span<const std::unique_ptr<Track>> tracks, std::size_t frames, std::mt19937& random
) {
    const Host host = test::disc_host();
    const Resampler clean(Filter::Clean);
    const auto voice = std::make_unique<StreamVoice>();
    std::vector<float> out(frames * 2);

    // All of them are there before the first ends.
    for (const std::unique_ptr<Track>& track : tracks) {
        track->work(host);
        CHECK(track->state() == TrackState::Ready);
    }

    voice->start(1, tracks.front().get(), tracks.front()->loops(), 0);

    for (const std::unique_ptr<Track>& track : tracks.subspan(1)) {
        voice->chain(track.get(), track->loops());
    }

    // Block after block.
    for (std::size_t at = 0; at < frames;) {
        const std::size_t count = std::min<std::size_t>(1 + random() % 200, frames - at);

        for (const std::unique_ptr<Track>& track : tracks) {
            track->work(host);
        }

        voice->add_to(clean, {}, std::span(out).subspan(at * 2, count * 2));
        voice->let_go();
        at += count;
    }

    return out;
}

// Checks that a loop of any length, from one frame on, and recordings put one after the other are the
// same as when they are written out as one: no seam, and no frame too many.
void loops_and_chains_have_no_seam() {
    constexpr std::size_t kFrames = 3000;
    std::mt19937 random{4};
    const std::filesystem::path folder = std::filesystem::temp_directory_path();
    const std::string name = "openrac_seams_" + std::to_string(std::random_device{}());
    const std::array<std::filesystem::path, 3> paths{
        folder / (name + "a.wav"), folder / (name + "b.wav"), folder / (name + "c.wav")
    };
    const auto make = [&](std::size_t n, std::span<const std::int16_t> samples, bool loop) {
        write_wav(paths[n], samples, 1);

        return std::make_unique<Track>(
            TrackFile{.sector = 1, .replacement = paths[n]}, TrackFile{}, loop
        );
    };
    float most = 0.0f;

    // Most of them shorter than the filter, some shorter than what it looks ahead.
    for (int n = 0; n < 150; ++n) {
        std::vector<std::int16_t> first(1 + random() % (n % 3 == 0 ? 300 : 40));
        std::vector<std::int16_t> loop(1 + random() % (n % 4 == 0 ? 300 : 40));

        for (std::vector<std::int16_t>* const samples : {&first, &loop}) {
            std::ranges::generate(*samples, [&] {
                return static_cast<std::int16_t>(static_cast<int>(random() % 40'000) - 20'000);
            });
        }

        // An intro and a loop after it, as the games have them; and both in one.
        std::vector<std::int16_t> written(first);

        while (written.size() < kFrames) {
            written.insert(written.end(), loop.begin(), loop.end());
        }

        std::array<std::unique_ptr<Track>, 2> apart{make(0, first, false), make(1, loop, true)};
        std::array<std::unique_ptr<Track>, 1> whole{make(2, written, false)};
        const std::vector<float> is = play_through(apart, kFrames, random);
        const std::vector<float> was = play_through(whole, kFrames, random);

        // Number by number.
        for (std::size_t i = 0; i < is.size(); ++i) {
            most = std::max(most, std::abs(is[i] - was[i]));
        }
    }

    // The place is worked out anew at each turn, which moves its last bits.
    CHECK(most < 1e-4f);

    for (const std::filesystem::path& path : paths) {
        std::filesystem::remove(path);
    }
}

// ---- A made-up game ----

// An engine and what it was asked for.
struct Player {
    std::unique_ptr<Engine> engine;      // The engine.
    std::vector<std::uint32_t> handles;  // What its plays gave.
    std::int64_t first = 0;              // The first of them.
    std::vector<float> mix;              // The last block.
};

// Returns which of its handles `handle` is, counted from 1; 0 for none.
std::int64_t number(const Player& player, std::uint32_t handle) {
    return handle == 0 ? 0 : handle - player.first + 1;
}

// Asks `player` for what `random` says. Returns what it answers.
std::vector<std::int64_t> ask(
    Player& player, std::span<const std::uint32_t> sectors, std::mt19937 random
) {
    Streams& streams = player.engine->streams();
    Sounds& sounds = player.engine->sounds();
    const auto some = [&] {
        return player.handles[random() % player.handles.size()];
    };
    const std::uint32_t what = random() % 24;
    const auto group = static_cast<std::int32_t>(1 + random() % 3);
    std::vector<std::int64_t> said;

    // Plays and queues the most often.
    if (what < 7) {
        const std::size_t which = random() % sectors.size();
        // A left side as long as the right one, as the discs have them, or one that is none. Before
        // Taunter each side of an unequal pair ended in a way of its own, by one frame.
        const std::size_t left = random() % 8 == 0 ? sectors.size() - 1 : which;
        const bool pair = random() % 3 == 0;
        const StreamRequest request{
            .sector = sectors[which],
            .left_sector = pair ? sectors[left] : 0,
            .volume = static_cast<std::int32_t>(random() % 0x500),
            .group = group,
            .queue_on = what < 3 ? some() : 0,
            .paused = random() % 8 == 0,
            .loop = random() % 4 == 0,
        };

        player.handles.push_back(streams.play(request));
        player.first = player.first == 0 ? player.handles.back() : player.first;
        said.push_back(number(player, player.handles.back()));
    } else if (what < 9) {
        streams.stop(some());
    } else if (what < 12) {
        streams.pause(some(), what != 9);
        streams.pause(some(), false);
    } else if (what < 14) {
        // One draw after the other: compilers work out the arguments of a call in orders of their own.
        const auto volume = static_cast<std::int32_t>(random() % 0x400);

        streams.set_volume(some(), volume);
    } else if (what == 14) {
        // The same.
        const auto mask = static_cast<std::int32_t>(random() % 4);

        said.push_back(number(player, sounds.set_params(some(), mask, {.volume = group * 0x100})));
    } else if (what == 15) {
        sounds.pause_groups(1u << group);
    } else if (what < 18) {
        sounds.continue_groups(0xF);
    } else if (what == 18) {
        sounds.set_group_volume(group, static_cast<std::int32_t>(0x200 + random() % 0x200));
    } else if (what == 19) {
        streams.set_group_gain(group, static_cast<float>(random() % 5) / 4.0f);
    } else if (what < 22) {
        streams.hold_music(what == 20);
    } else if (what == 22) {
        sounds.stop(some());
        said.push_back(sounds.playing(some()) ? 1 : 0);
    } else if (random() % 20 == 0) {
        streams.stop(0);
        sounds.stop_all();
    }

    return said;
}

// Returns every answer `player` has now.
std::vector<std::int64_t> answers(Player& player) {
    Streams& streams = player.engine->streams();
    std::array<StreamState, 80> states;
    std::vector<std::int64_t> said;
    const std::size_t count = streams.states(states);

    // The streams as they are.
    for (const StreamState& state : std::span(states).first(count)) {
        said.insert(
            said.end(),
            {number(player, state.handle),
             number(player, state.newest),
             state.group,
             state.rate,
             state.paused ? 1 : 0,
             static_cast<std::int64_t>(state.heard)}
        );
    }

    // The last handles, most of them over.
    for (const std::uint32_t handle : player.handles) {
        said.insert(
            said.end(),
            {streams.live(handle) ? 1 : 0,
             streams.buffered(handle) ? 1 : 0,
             streams.remaining_ms(handle),
             player.engine->sounds().playing(handle) ? 1 : 0}
        );
    }

    return said;
}

// The frames the made-up output has not played yet.
std::size_t g_unheard = 0;

// Plays two minutes of a made-up game of recordings with the numbers of `seed`. Returns what came of it.
test::Record play_game(std::uint32_t seed) {
    std::mt19937 random{seed};
    std::vector<std::uint32_t> sectors;
    Player player{std::make_unique<PlayingEngine>(test::disc_host()), {0}, 0, {}};
    test::Record record;
    int heard = 0;

    // From a few samples to four seconds, at the discs' rates.
    for (const std::size_t blocks : {1u, 3u, 40u, 400u, 1500u, 3000u, 7000u}) {
        constexpr std::array<std::uint32_t, 4> kRates{44'100, 44'056, 22'050, 48'000};

        sectors.push_back(
            test::put_vag(test::noise_blocks(blocks, random), kRates[sectors.size() % 4])
        );
    }

    // One that is none.
    sectors.push_back(test::put_vag({}, 44'100));
    player.engine->streams().read_at_once(true);
    // The output mixes ahead in every second game.
    player.engine->set_unheard(
        seed % 2 == 0 ? [](void*) { return g_unheard; } : UnheardFrames{nullptr}, nullptr
    );

    // Two minutes of 60 ticks a second.
    for (int tick = 0; tick < 7200; ++tick) {
        const std::mt19937 choice{static_cast<std::uint32_t>(random())};

        // A quarter of them ask for something.
        if (random() % 4 == 0) {
            for (const std::int64_t answer : ask(player, sectors, choice)) {
                record.said(answer);
            }
        }

        g_unheard = 960 + random() % 400;
        player.mix.resize(1600);
        player.engine->render(player.mix);
        record.heard(player.mix);
        heard += std::ranges::max(player.mix) > 0.0f ? 1 : 0;

        for (const std::int64_t answer : answers(player)) {
            record.said(answer);
        }

        // The last ones are asked about.
        if (player.handles.size() > 12) {
            player.handles.erase(player.handles.begin());
        }

        // Half a minute.
        if (tick % 1800 == 1799) {
            record.part();
        }
    }

    CHECK(heard > 3000);

    return record;
}

// ---- Dry ----

// Waits until `done`, for ten seconds at most. Returns whether it came to that.
bool wait_for(const std::function<bool()>& done) {
    // A look every millisecond.
    for (int n = 0; n < 10'000 && !done(); ++n) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    return done();
}

// Checks a disc that says nothing for a while: the tone fades out, stands still, fades in and goes on
// from the sample it was at.
void a_dry_ring_waits() {
    // 4 s of a tone whose period divides nothing.
    const std::vector<std::int16_t> tone = test::sounds::sine(441.0, 44'100, 176'400, 0.5);
    const std::uint32_t sector = test::put_vag(assets::encode_adpcm(tone, false), 44'100);
    const auto rig = std::make_unique<test::WholeCore>(Filter::Clean, false);
    const std::uint32_t stream =
        rig->recordings.play({.sector = sector, .volume = 0x400, .group = 1});

    CHECK(stream != 0);
    // The rest waits, with the ring full of a second and a half.
    CHECK(wait_for([&] { return rig->recordings.buffered(stream); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    test::disc_waits = true;
    rig->run(96'000);
    const std::int32_t left = rig->recordings.remaining_ms(stream);

    CHECK(rig->recordings.live(stream));
    rig->run(24'000);
    CHECK(rig->recordings.remaining_ms(stream) == left);
    // It stood still for the last half second, silent.
    CHECK(std::ranges::all_of(std::span(rig->mix).last(48'000), [](float s) { return s == 0.0f; }));
    test::disc_waits = false;
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    // To its end.
    for (int n = 0; n < 1000 && rig->recordings.live(stream); ++n) {
        rig->run(240);
        std::this_thread::sleep_for(std::chrono::microseconds(500));
    }

    CHECK(!rig->recordings.live(stream));
    float steepest = 0.0f;
    std::size_t sounding = 0;

    // No step is larger than the tone's own, 0.5 * 2 pi * 441 / 48000, but for its sharp start and end.
    for (std::size_t n = 80; n < rig->mix.size(); ++n) {
        // The end is somewhere in the last quantum.
        if (n + 480 < rig->mix.size()) {
            steepest = std::max(steepest, std::abs(rig->mix[n] - rig->mix[n - 2]));
        }

        sounding += rig->mix[n] != 0.0f ? 1 : 0;
    }

    CHECK(steepest < 0.031f);
    // All of it was played: 4 s, the fades' frames being its own.
    CHECK(sounding / 2 > 191'000 && sounding / 2 < 193'000);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    pieces_are_the_whole();
    a_pack_replaces_a_recording();
    what_cannot_be_read_fails();
    loops_and_chains_have_no_seam();
    a_dry_ring_waits();

    CHECK(play_game(1).is(0x7225'6FA9'8791'3E1E, {0.238467, 0.354800, 0.060398, 0.327965}));
    CHECK(play_game(2).is(0x5997'4092'C042'7F5B, {0.068623, 0.051501, 0.070136, 0.031903}));
    CHECK(play_game(3).is(0xA69D'59F0'33FE'0797, {0.112718, 0.124008, 0.101040, 0.146761}));
    CHECK(play_game(4).is(0x0903'B1FA'6373'454F, {0.086696, 0.028197, 0.108349, 0.104074}));
    CHECK(play_game(5).is(0x65CE'128C'5091'57F1, {0.105343, 0.089828, 0.123251, 0.057188}));
    CHECK(play_game(6).is(0xF346'D2EF'6DB9'CFCA, {0.058827, 0.058705, 0.068681, 0.047208}));

    return test::result();
}
