// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The voice chat in the sound engine: each player's voice from its place, no later than before Taunter, gone at
// once when it is cut, kept in step with the speaker's clock, and never in what is recorded. No server, no network and
// no microphone: the packets, their delays and the devices are made up here.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <memory>
#include <numbers>
#include <numeric>
#include <random>
#include <span>
#include <thread>
#include <vector>

#include "taunter/api/capture.h"
#include "taunter/api/voice_source.h"
#include "taunter/control/playing_engine.h"
#include "taunter/mix/master.h"
#include "taunter/streams/chat_player.h"
#include "tests/check.h"
#include "tests/taunter/made_up_disc.h"
#include "tests/taunter/realtime_guard.h"
#include "voice/permission.h"
#include "voice/session.h"

using namespace openrac;
using namespace openrac::taunter;

namespace {

// The frames mixed at once, and in a turn of the chat's thread.
constexpr std::size_t kQuantum = 240;
constexpr std::size_t kTurn = 480;

// Returns `frames` samples of a tone at `hertz`, from its frame `from` on.
std::vector<float> tone(double hertz, std::size_t frames, float level, std::size_t from = 0) {
    std::vector<float> samples(frames);

    for (std::size_t n = 0; n < frames; ++n) {
        samples[n] =
            level
            * static_cast<float>(
                std::sin(static_cast<double>(from + n) * hertz * 2.0 * std::numbers::pi / 48'000.0)
            );
    }

    return samples;
}

// Mixes the next `frames` frames of `player`, on a watched thread, onto the end of `out`.
void mix(ChatPlayer& player, std::size_t frames, std::vector<float>& out) {
    // A quantum at a time.
    for (std::size_t done = 0; done < frames; done += kQuantum) {
        const std::size_t at = out.size();

        out.resize(at + kQuantum * 2);

        const test::RealtimeGuard guard;

        player.add_to(std::span(out).subspan(at), Layout::Stereo, 1.0f);
    }
}

// Returns the root of the mean square of side `side` of `mix`, from frame `from` on.
double loudness(std::span<const float> mix, std::size_t side, std::size_t from = 0) {
    double sum = 0.0;

    for (std::size_t n = from * 2 + side; n < mix.size(); n += 2) {
        sum += static_cast<double>(mix[n]) * mix[n];
    }

    return std::sqrt(sum * 2.0 / static_cast<double>(mix.size() - from * 2));
}

// Without a place a voice is what the player said, on both sides; with one it is as loud on each as before Taunter,
// but for what is behind.
void placed_as_before() {
    const std::vector<float> said = tone(300.0, 4'800, 0.3f);
    const auto place = [&said](const SoundSpot& where, float volume) {
        const auto player = std::make_unique<ChatPlayer>();
        std::vector<float> out;

        for (std::size_t at = 0; at < said.size(); at += kTurn) {
            CHECK(player->push(0, {std::span(said).subspan(at, kTurn), where, volume, at == 0}));
            mix(*player, kTurn, out);
        }

        return out;
    };
    const std::vector<float> middle = place({}, 1.0f);

    // After the first moment, in which it comes up.
    for (std::size_t n = 64; n < said.size(); ++n) {
        CHECK(std::abs(middle[n * 2] - said[n]) < 0.0001f && middle[n * 2 + 1] == middle[n * 2]);
    }

    CHECK(std::abs(loudness(place({}, 0.5f), 0) / loudness(middle, 0) - 0.5) < 0.01);

    // Left, right, before, above and in between, near and far.
    for (const voice::Vector& at :
         {voice::Vector{2, 0, 0},
          voice::Vector{-2, 0, 0},
          voice::Vector{0, 5, 0},
          voice::Vector{0, 0, 9},
          voice::Vector{20, 15, 3},
          voice::Vector{-60, 30, 0},
          voice::Vector{0, 300, 0}}) {
        voice::Listener listener;
        voice::Source source;

        listener.left = {1, 0, 0};
        listener.front = {0, 1, 0};
        listener.up = {0, 0, 1};
        listener.spatial = true;
        source.located = true;
        source.position = at;

        voice::Spatial before;
        voice::Mono mono{};
        std::vector<float> old;

        for (std::size_t n = 0; n < said.size(); n += kTurn) {
            voice::Stereo part{};

            std::copy_n(said.begin() + static_cast<std::ptrdiff_t>(n), kTurn, mono.begin());
            before.render(listener, source, mono, part);
            old.insert(old.end(), part.begin(), part.end());
        }

        const std::vector<float> now = place(voice::place_of(listener, source), 1.0f);

        for (std::size_t side = 0; side < 2; ++side) {
            CHECK(std::abs(loudness(now, side, 960) / loudness(old, side, 960) - 1.0) < 0.01);
        }
    }
}

// What is cut is gone in the next quantum: only its last frame goes down to silence.
void cut_at_once() {
    const auto player = std::make_unique<ChatPlayer>();
    std::vector<float> out;

    CHECK(player->push(3, {tone(1'000.0, kTurn, 0.5f), {}, 1.0f, true}));
    CHECK(player->push(3, {tone(1'000.0, kTurn, 0.5f), {}, 1.0f, true}));
    mix(*player, kQuantum + 240, out);
    player->cut(3);
    CHECK(player->queued(3) == 0);
    out.clear();
    mix(*player, kTurn, out);

    // Never louder than the frame before: there is no word of it.
    for (std::size_t n = 1; n < out.size() / 2; ++n) {
        CHECK(std::abs(out[n * 2]) <= std::abs(out[n * 2 - 2]));
        CHECK(n < 128 || out[n * 2] == 0.0f);
    }

    // And another may have its place in the same turn.
    CHECK(player->push(3, {tone(500.0, kTurn, 0.5f), {}, 1.0f, true}));
    player->cut(3);
    CHECK(player->push(3, {tone(500.0, kTurn, 0.1f), {}, 1.0f, true}));
    out.clear();
    mix(*player, kTurn, out);
    CHECK(*std::ranges::max_element(out) <= 0.1001f);
    CHECK(loudness(out, 0) > 0.05);
}

// A recording never has a voice in it: it is, bit for bit, the one of a game in which nobody speaks, even while
// the voices are so loud that the limiter works.
void never_recorded() {
    const auto play = [](bool chat, std::vector<float>& heard) {
        const auto engine = std::make_unique<PlayingEngine>(test::disc_host());
        const auto master = std::make_unique<Master>();
        std::vector<float> recorded;
        std::vector<std::int16_t> samples;

        for (const float sample : tone(200.0, 48'000, 0.7f)) {
            samples.push_back(static_cast<std::int16_t>(sample * 32'767.0f));
        }

        engine->ticked();
        CHECK(engine->mods().play(engine->mods().add(samples, 1, 48'000), 1.0f, 1.0f, true) != 0);

        for (int turn = 0; turn < 100; ++turn) {
            // Eight of them.
            for (std::size_t voice = 0; chat && voice < kChatVoices; ++voice) {
                engine->chat()->push(voice, {tone(700.0, kTurn, 0.6f), {}, 1.0f, true});
            }

            std::vector<float> mixed(kTurn * 2);
            std::vector<float> dump(kTurn * 2);

            engine->ticked();
            engine->render(mixed);
            master->finish(*engine, mixed, 1.0f, dump);
            recorded.insert(recorded.end(), dump.begin(), dump.end());
            heard.insert(heard.end(), mixed.begin(), mixed.end());
        }

        return recorded;
    };
    std::vector<float> with;
    std::vector<float> without;
    const std::vector<float> recorded = play(true, with);

    CHECK(recorded == play(false, without));
    CHECK(recorded == without);
    CHECK(with != without);
    CHECK(loudness(recorded, 0) > 0.3);
}

// Whoever takes the echo out later is given what the device gets.
void echo_tap() {
    const auto engine = std::make_unique<PlayingEngine>(test::disc_host());
    const auto master = std::make_unique<Master>(0);
    std::vector<float> mixed(kTurn * 2);
    std::vector<float> tapped(kTurn);

    // Nobody listens yet.
    engine->render(mixed);
    master->finish(*engine, mixed, 1.0f, {});
    CHECK(master->echo().ready() == 0);

    master->echo().listen(true);
    engine->chat()->push(0, {tone(700.0, kTurn, 0.4f), {}, 1.0f, true});
    engine->render(mixed);
    master->finish(*engine, mixed, 1.0f, {});
    CHECK(master->echo().end() == engine->next_frame());
    CHECK(master->echo().take(tapped) == kTurn);

    for (std::size_t n = 0; n < kTurn; ++n) {
        CHECK(tapped[n] == (mixed[n * 2] + mixed[n * 2 + 1]) / 2.0f);
    }

    CHECK(loudness(mixed, 0) > 0.1);
}

// ---- From the microphone to the ear ----

// One speaker's microphone and network. Times are in milliseconds.
class Speaker {
public:
    // Speaks as `session`; its clock is `fast` faster than ours, and a packet takes 20 to 20 + `unrest`.
    Speaker(std::uint32_t session, double fast, int unrest, unsigned seed = 5)
        : m_random(seed),
          m_fast(fast),
          m_unrest(unrest) {
        m_settings.scene.local = session;
        m_settings.scene.revision = 7;
        m_settings.push = true;
        m_settings.held = true;
        voice::write32(voice::Buffer(m_message), session);
        voice::write32(voice::Buffer(m_message).subspan(4), 7);
    }

    // Speaks up to `now` and has `mixer` get what has arrived by then. `said` gives the sample at a frame of the
    // speaker's own clock.
    template <typename Said>
    void speak(std::int64_t now, voice::Mixer& mixer, const voice::Scene& scene, const Said& said) {
        // Block by block of the microphone.
        while (static_cast<double>((m_blocks + 1) * 10)
               <= static_cast<double>(now) * (1.0 + m_fast)) {
            voice::Mono block{};
            float meter = 0.0f;

            for (std::size_t n = 0; n < block.size(); ++n) {
                block[n] = said(m_blocks * 480 + static_cast<std::int64_t>(n));
            }

            ++m_blocks;
            const voice::Bytes packet = m_capture.process(m_settings, block, now, meter);

            if (!packet.empty()) {
                voice::write32(voice::Buffer(m_message).subspan(8), ++m_sequence);
                std::ranges::copy(packet, m_message.begin() + 12);
                m_way.push_back(
                    {now + 20
                         + static_cast<std::int64_t>(
                             m_random() % static_cast<unsigned>(m_unrest + 1)
                         ),
                     std::vector<std::uint8_t>(
                         m_message.begin(),
                         m_message.begin() + 12 + static_cast<std::ptrdiff_t>(packet.size())
                     )}
                );
            }
        }

        // What has arrived, in the order it does.
        for (std::size_t n = 0; n < m_way.size();) {
            if (m_way[n].at > now) {
                ++n;
                continue;
            }

            m_lost += mixer.accept(scene, m_way[n].message, now) ? 0 : 1;
            m_way.erase(m_way.begin() + static_cast<std::ptrdiff_t>(n));
        }
    }

    // Returns how many packets were of no use.
    [[nodiscard]] int lost() const { return m_lost; }

private:
    // A packet on its way.
    struct Packet {
        std::int64_t at;                    // When it arrives.
        std::vector<std::uint8_t> message;  // What it is.
    };

    voice::Settings m_settings;
    voice::Capture m_capture;
    voice::Packet m_message{};
    std::deque<Packet> m_way;
    std::mt19937 m_random;
    double m_fast;
    int m_unrest;
    std::int64_t m_blocks = 0;
    std::uint32_t m_sequence = 0;
    int m_lost = 0;
};

// The two ways to the ear.
enum class Way {
    Before,  // One block of all voices, through a ring.
    Engine,  // The sound engine.
};

// Runs a listener for `ms` milliseconds: the chat's thread every 10 ms, up to `late` too late, the output every 5 ms.
// Calls `turn` in each of the thread's turns. Returns what is heard.
template <typename Turn>
std::vector<float> listen(Way way, voice::Mixer& mixer, int ms, int late, const Turn& turn) {
    const auto player = std::make_unique<ChatPlayer>();
    const auto ring = std::make_unique<voice::Samples<voice::kBlock * 8>>();
    std::vector<float> out;
    std::mt19937 random(3);
    std::int64_t next = 0;

    for (std::int64_t now = 0; now < ms; ++now) {
        // Turns that are late are made up for at once, as Session::run does.
        while (now
               >= next + static_cast<std::int64_t>(random() % static_cast<unsigned>(late + 1))) {
            const voice::Scene& scene = turn(now);

            if (way == Way::Engine) {
                mixer.feed(scene, now, *player);
            } else {
                voice::Stereo block{};

                mixer.render(scene, now, block);
                ring->push(block);
            }

            next += 10;
        }

        if (now % 5 == 0) {
            const std::size_t at = out.size();

            if (way == Way::Engine) {
                mix(*player, kQuantum, out);
            } else {
                out.resize(at + kQuantum * 2);
                ring->pop(std::span(out).subspan(at), true);
            }
        }
    }

    return out;
}

// Returns a scene in which `voices` others, from 1 on, may be heard.
voice::Scene room(std::size_t voices) {
    voice::Scene scene;

    scene.revision = 7;
    scene.local = 99;

    for (std::size_t n = 0; n < voices; ++n) {
        scene.sources[n].session = static_cast<std::uint32_t>(n + 1);
    }

    return scene;
}

// Returns the milliseconds from each beginning of speech to when it is heard, on average. Speech begins every
// second and lasts for 0.6 s.
double delay(Way way, int unrest, int late, unsigned seed) {
    constexpr int kSeconds = 60;
    Speaker speaker(1, 0.0, unrest, seed);
    const auto mixer = std::make_unique<voice::Mixer>();
    const voice::Scene scene = room(1);
    const std::vector<float> heard =
        listen(way, *mixer, kSeconds * 1000, late, [&](std::int64_t now) -> const voice::Scene& {
            speaker.speak(now, *mixer, scene, [](std::int64_t frame) {
                return frame % 48'000 < 28'800
                           ? 0.4f * std::sin(static_cast<float>(frame % 48'000) * 0.06f)
                           : 0.0f;
            });
            return scene;
        });
    double sum = 0.0;
    int count = 0;

    // The first second is for both to settle in.
    for (int second = 1; second < kSeconds - 1; ++second) {
        const auto from = static_cast<std::size_t>(second) * 48'000;

        for (std::size_t n = from; n < from + 24'000; ++n) {
            if (std::abs(heard[n * 2]) > 0.1f) {
                sum += static_cast<double>(n - from) / 48.0;
                ++count;
                break;
            }
        }
    }

    CHECK(count == kSeconds - 2);

    return sum / count;
}

// A voice is heard no later than before Taunter, on a calm network and thread and on worse ones.
void no_later_than_before() {
    for (const auto& [unrest, late] :
         {std::pair{40, 0},
          std::pair{0, 0},
          std::pair{10, 2},
          std::pair{40, 5},
          std::pair{40, 15}}) {
        constexpr unsigned kRuns = 8;
        double before = 0.0;
        double now = 0.0;

        // Other packets are late in each.
        for (unsigned seed = 1; seed <= kRuns; ++seed) {
            before += delay(Way::Before, unrest, late, seed) / kRuns;
            now += delay(Way::Engine, unrest, late, seed) / kRuns;
        }

        std::printf(
            "delay with packets %d ms and turns %d ms late at most: before %.1f ms, now %.1f ms\n",
            unrest,
            late,
            before,
            now
        );
        CHECK(now <= before + 0.5);
    }
}

// Returns the longest stretch of `heard`, in milliseconds, in which there is next to nothing, from frame `from` on.
double longest_gap(std::span<const float> heard, std::size_t from) {
    std::size_t most = 0;
    std::size_t length = 0;

    for (std::size_t n = from; n < heard.size() / 2; ++n) {
        length = std::abs(heard[n * 2]) < 0.004f ? length + 1 : 0;
        most = std::max(most, length);
    }

    return static_cast<double>(most) / 48.0;
}

// A speaker whose clock is off for a minute, without a pause: no gap, no packet too many.
void a_speakers_clock() {
    for (const double fast : {0.003, -0.003, 0.0001}) {
        Speaker speaker(1, fast, 15);
        const auto mixer = std::make_unique<voice::Mixer>();
        const voice::Scene scene = room(1);
        const auto run = [&](Way way, Speaker& who, voice::Mixer& to) {
            return listen(way, to, 60'000, 2, [&](std::int64_t now) -> const voice::Scene& {
                who.speak(now, to, scene, [](std::int64_t frame) {
                    return 0.4f * std::sin(static_cast<float>(frame % 96'000) * 0.0523599f);
                });
                return scene;
            });
        };
        const double gap = longest_gap(run(Way::Engine, speaker, *mixer), 48'000);
        Speaker same(1, fast, 15);
        const auto old = std::make_unique<voice::Mixer>();
        const double old_gap = longest_gap(run(Way::Before, same, *old), 48'000);

        std::printf(
            "a clock %+.2f %% off: longest gap %.1f ms, %d packets lost; before %.1f ms, %d\n",
            fast * 100.0,
            gap,
            speaker.lost(),
            old_gap,
            same.lost()
        );
        CHECK(gap < 5.0);
        CHECK(speaker.lost() == 0);
    }
}

// Eight players speak at once, each at a tone of its own, and all are heard without a gap. Four while the server
// has no more.
void eight_voices() {
    const auto mixer = std::make_unique<voice::Mixer>(voice::kVoices);
    voice::Scene scene = room(8);

    // Together they stay under the most there may be.
    for (voice::Source& source : scene.sources) {
        source.volume = 0.2f;
    }

    std::vector<std::unique_ptr<Speaker>> speakers;

    for (std::uint32_t n = 1; n <= 8; ++n) {
        speakers.push_back(std::make_unique<Speaker>(n, 0.0, 10));
    }

    const std::vector<float> heard =
        listen(Way::Engine, *mixer, 4'000, 2, [&](std::int64_t now) -> const voice::Scene& {
            for (std::size_t n = 0; n < speakers.size(); ++n) {
                speakers[n]->speak(now, *mixer, scene, [n](std::int64_t frame) {
                    return 0.4f
                           * std::sin(
                               static_cast<float>(frame % 48'000) * 2.0f * std::numbers::pi_v<float>
                               * static_cast<float>(400 + 100 * n) / 48'000.0f
                           );
                });
            }
            return scene;
        });

    CHECK(std::ranges::count(mixer->speaking(4'000), 0U) == 0);
    CHECK(*std::ranges::max_element(heard) < 0.81f);

    // Each tone, over the last second.
    for (std::size_t n = 0; n < speakers.size(); ++n) {
        const double turn = 2.0 * std::numbers::pi * static_cast<double>(400 + 100 * n) / 48'000.0;
        double sine = 0.0;
        double cosine = 0.0;

        for (std::size_t frame = 0; frame < 48'000; ++frame) {
            const double sample = heard[heard.size() - 96'000 + frame * 2];

            sine += sample * std::sin(turn * static_cast<double>(frame));
            cosine += sample * std::cos(turn * static_cast<double>(frame));
        }

        CHECK(std::hypot(sine, cosine) / 24'000.0 > 0.03);
        CHECK(speakers[n]->lost() == 0);
    }
}

// A mute and a change of team are heard at once, a player who leaves fades within 20 ms.
void who_may_be_heard() {
    enum class Change {
        Mute,
        Team,
        Leave
    };

    for (const Change change : {Change::Mute, Change::Team, Change::Leave}) {
        Speaker speaker(1, 0.0, 0);
        const auto mixer = std::make_unique<voice::Mixer>();
        voice::Scene scene = room(1);
        constexpr std::int64_t kWhen = 1'000;

        scene.teams = change != Change::Leave;
        scene.team = scene.sources[0].team = 1;

        const std::vector<float> heard =
            listen(Way::Engine, *mixer, 1'500, 0, [&](std::int64_t now) -> const voice::Scene& {
                if (now == kWhen && change == Change::Mute) {
                    scene.sources[0].volume = 0.0f;
                } else if (now == kWhen && change == Change::Team) {
                    scene.sources[0].team = 0;
                    ++scene.revision;
                } else if (now == kWhen) {
                    scene.sources[0].session = 0;
                    ++scene.revision;
                }

                speaker.speak(now, *mixer, scene, [](std::int64_t frame) {
                    return 0.4f * std::sin(static_cast<float>(frame % 96'000) * 0.0523599f);
                });
                return scene;
            });
        constexpr std::size_t kFrame = kWhen * 48;
        // The last frame's way down, and the fade.
        const std::size_t after = change == Change::Leave ? 960 + 128 : 128;

        CHECK(loudness(std::span(heard).first(kFrame * 2), 0, kFrame - 9'600) > 0.1);
        CHECK(loudness(heard, 0, kFrame + after) == 0.0);
        CHECK(
            change != Change::Leave
            || loudness(std::span(heard).first((kFrame + 480) * 2), 0, kFrame) > 0.05
        );
    }
}

// ---- The whole chat, with devices that are made up ----

// What the made-up devices were asked for.
struct Asked {
    std::atomic<int> microphones{0};     // How often a microphone was opened.
    std::atomic<int> outputs{0};         // How often an output was.
    std::atomic<bool> listening{false};  // True while a microphone is open.
};

Asked
    g_asked;  // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): Session makes its devices itself

// A microphone that hears a tone, and an output that plays nothing.
class MadeUpDevices final : public ChatDevices {
public:
    ~MadeUpDevices() override { close(true); }

    ChatDeviceList scan() override {
        ChatDeviceList list;

        list.inputs[0].key = 5;
        list.outputs[0].key = 6;

        // The microphone's thread, as far as there is one: scan() and changed() are asked every turn.
        return list;
    }

    bool open(bool input, int /*key*/) override {
        close(input);
        ++(input ? g_asked.microphones : g_asked.outputs);

        if (input) {
            g_asked.listening = true;
            m_since = std::chrono::steady_clock::now();
            m_heard = 0;
        }

        return true;
    }

    void close(bool input) override {
        if (input) {
            g_asked.listening = false;
            capture.discard();
        } else {
            playback.discard();
        }
    }

    // Asked in every turn: hears what there was to hear since the last.
    bool changed() override {
        const auto passed = std::chrono::steady_clock::now() - m_since;
        const auto until =
            std::chrono::duration_cast<std::chrono::milliseconds>(passed).count() / 10;

        for (; g_asked.listening && m_heard < until; ++m_heard) {
            capture.push(tone(1'000.0, kTurn, 0.3f));
        }

        return false;
    }

    void flush_playback() override {}

private:
    std::chrono::steady_clock::time_point m_since;  // When the microphone was opened.
    std::int64_t m_heard = 0;                       // The blocks it has heard.
};

// The microphone's test through the whole chat: the made-up one is opened, heard in the engine, and closed and silent
// as soon as the player mutes it; and an output of the chat's own gets the voices in the engine's place.
void the_players_own_voice() {
    // One game on the computer has the microphone at a time, made up or not.
    if (const voice::CaptureLease lease; !lease.owned()) {
        std::printf("the microphone's test is left out: another game on this computer has it\n");
        return;
    }

    const auto player = std::make_unique<ChatPlayer>();
    const auto session = std::make_unique<voice::Session>([]() -> std::unique_ptr<ChatDevices> {
        return std::make_unique<MadeUpDevices>();
    });
    // As the server offers it: voice alone. The address is this computer's, where nobody answers.
    std::array<std::uint8_t, 81> offer{};
    openrac_peer peer{};

    offer[0] = 1;
    offer[4] = 3;
    offer[8] = 7;
    offer[12] = 9;
    offer[16] = 5;
    // Two keys that differ.
    std::iota(offer.begin() + 17, offer.end(), std::uint8_t{0});
    peer.ip[0] = 127;
    peer.ip[3] = 1;
    CHECK(session->setup(peer, offer, 7));
    session->reserve();

    voice::Settings settings;
    std::vector<float> out;
    const auto run = [&](int ms) {
        out.clear();

        // In real time, since the chat's thread is.
        for (int n = 0; n < ms / 5; ++n) {
            session->tick(settings, true);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            mix(*player, kQuantum, out);
        }
    };

    settings.engine = player.get();
    settings.test = true;
    run(400);
    CHECK(g_asked.microphones == 1 && g_asked.outputs == 0 && g_asked.listening);
    CHECK(loudness(out, 0, 9'600) > 0.05);

    settings.mute = true;
    run(100);
    CHECK(!g_asked.listening);
    run(100);
    CHECK(loudness(out, 0) == 0.0);

    settings.mute = false;
    settings.output = 6;
    run(200);
    CHECK(g_asked.outputs == 1 && g_asked.microphones == 2);
    CHECK(loudness(out, 0) == 0.0);
    session->close();
    CHECK(!g_asked.listening);
}

}  // namespace

// Where a team mate is for the listener with the player's team radio on: from his place near by, over the radio far
// away or when nobody knows where he is; and without it in the middle, as ever.
void a_team_mates_place() {
    using voice::Listener;
    using voice::Source;
    Listener listener{
        .left = {0.0f, 1.0f, 0.0f}, .front = {1.0f, 0.0f, 0.0f}, .up = {0.0f, 0.0f, 1.0f}
    };
    Source mate{.position = {10.0f, 0.0f, 0.0f}, .located = true, .walls = 1.0f};

    CHECK(!voice::place_of(listener, mate).placed);
    CHECK(voice::place_of(listener, mate).radio == 0.0f);
    listener.radio = true;
    const SoundSpot near = voice::place_of(listener, mate);

    CHECK(near.placed && near.radio == 0.0f && near.walls == 1.0f && near.direction[2] == 10.0f);
    mate.position = {30.0f, 0.0f, 0.0f};
    CHECK(std::abs(voice::place_of(listener, mate).radio - 0.5f) < 1e-3f);
    mate.position = {300.0f, 0.0f, 0.0f};
    CHECK(voice::place_of(listener, mate).radio == 1.0f);
    mate.located = false;
    CHECK(voice::place_of(listener, mate).radio == 1.0f);
}

int main() {
    placed_as_before();
    cut_at_once();
    never_recorded();
    echo_tap();
    no_later_than_before();
    a_speakers_clock();
    eight_voices();
    who_may_be_heard();
    the_players_own_voice();
    a_team_mates_place();

    return test::result();
}
