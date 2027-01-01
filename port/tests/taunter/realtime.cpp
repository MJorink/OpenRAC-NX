// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the plan asks of the mixer thread (its chapter 7): that the guard which watches it in every
// test (realtime_guard.h) sees each thing that is not allowed; that a quantum asks the kernel for
// nothing at all, on Linux, where the kernel can refuse a thread; and that the smallest numbers are
// taken as 0 on its threads alone, with what that changes.

#include <algorithm>
#include <array>
#include <cfenv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "common/joining_thread.h"
#include "common/log.h"
#include "taunter/control/registry.h"
#include "taunter/mix/float_mode.h"
#include "taunter/mix/limiter.h"
#include "tests/check.h"
#include "tests/taunter/made_up_sounds.h"
#include "tests/taunter/realtime_guard.h"
#include "tests/taunter/stand_in_mixer.h"

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define OPENRAC_SANITIZED 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define OPENRAC_SANITIZED 1
#endif

// Where the guard sees more than operator new and delete.
#if !defined(OPENRAC_SANITIZED) && ((defined(_WIN32) && defined(_M_X64)) || defined(__GLIBC__))
#define OPENRAC_GUARD_SEES_ALL 1
#endif

#if defined(OPENRAC_GUARD_SEES_ALL) && defined(__linux__) && defined(__x86_64__)
#define OPENRAC_KERNEL_REFUSES 1
#include <csignal>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

using namespace openrac;
using namespace openrac::taunter;
using test::Fault;
using test::RealtimeGuard;
using test::sounds::BankSound;
using test::sounds::Lasts;

namespace {

// ---- The guard ----

// Returns the first thing the guard sees `act` do on a watched thread.
Fault seen(const std::function<void()>& act) {
    const RealtimeGuard guard;

    act();

    return RealtimeGuard::take_fault();
}

// Checks that the guard sees the heap, whatever it is watched for.
void the_heap_is_seen() {
    std::unique_ptr<int> kept;
    // Out here too: a compiler may leave out memory that nothing uses.
    std::string text;

    CHECK(seen([] {}) == Fault::None);
    CHECK(seen([&] { kept = std::make_unique<int>(1); }) == Fault::Heap);
    CHECK(seen([&] { kept.reset(); }) == Fault::Heap);
    CHECK(seen([&] { text.assign(100, 'x'); }) == Fault::Heap);
    // Not on a thread that is not watched, though another is.
    const RealtimeGuard guard;
    {
        // The thread itself is made on the heap, by this one.
        const JoiningThread other([] { const std::vector<int> numbers(100); });
    }
    CHECK(RealtimeGuard::take_fault() != Fault::None);
}

#if defined(OPENRAC_GUARD_SEES_ALL)

// Returns the length of a name made at the function's first use.
std::size_t first_use() {
    // Its first use takes a lock, though nothing in the line looks like one.
    static const std::size_t length = std::filesystem::path("a").string().size();

    return length;
}

// Checks that the guard sees every other thing a mixer may not do, each done on purpose.
void the_rest_is_seen() {
    std::mutex mutex;
    void* memory = nullptr;
    std::FILE* file = nullptr;
    const std::string path = (std::filesystem::temp_directory_path() / "openrac_guard").string();

    CHECK(seen([&] { memory = std::malloc(10); }) == Fault::Heap);
    CHECK(seen([&] { std::free(memory); }) == Fault::Heap);
    CHECK(seen([&] { const std::scoped_lock lock(mutex); }) == Fault::Lock);
    CHECK(seen([&] { (void)mutex.try_lock(); }) == Fault::Lock);
    mutex.unlock();
    CHECK(seen([] { (void)first_use(); }) != Fault::None);
    // A line with nothing to format may fit in no memory of its own; it still takes the lock.
    CHECK(seen([] { log::write(log::Level::Warn, "a line for the test"); }) == Fault::Lock);
    CHECK(seen([] { log::warn("a line for the test: {}", 1); }) != Fault::None);
    CHECK(seen([&] { file = std::fopen(path.c_str(), "wb"); }) == Fault::File);
    CHECK(seen([&] { std::fwrite(path.data(), 1, path.size(), file); }) == Fault::File);
    CHECK(seen([] { std::this_thread::yield(); }) == Fault::System);
    CHECK(seen([] { std::this_thread::sleep_for(std::chrono::milliseconds(2)); }) != Fault::None);
    std::fclose(file);
    std::filesystem::remove(path);
    CHECK(
        seen([] {
            // The exception's own memory comes first, or the throw itself, by the library.
            try {
                throw std::runtime_error("for the test");
            } catch (const std::exception&) {
                (void)0;
            }
        })
        != Fault::None
    );
    CHECK(
        seen([] {
            // One with no memory of its own.
            try {
                throw 1;
            } catch (int) {
                (void)0;
            }
        })
        == Fault::Throw
    );
    // What is allowed: copying, mathematics, the time.
    CHECK(
        seen([] {
            std::array<float, 100> numbers{};

            numbers.fill(
                static_cast<float>(std::chrono::steady_clock::now().time_since_epoch().count())
            );
            std::ranges::sort(numbers);
            CHECK(std::sqrt(numbers[0]) + std::exp(-1.0f) > 0.0f);
        })
        == Fault::None
    );
}

#endif

// ---- A game ----

// A game of everything the core plays, on a mixer that is watched.
class Game {
public:
    // One whose samples are read with `filter`.
    explicit Game(Filter filter = Filter::Clean) : mixer(lanes, events, test::kOneBus, filter) {
        constexpr std::array<BankSound, 3> kSounds{
            BankSound{.lasts = Lasts::Once, .reverb = true},
            BankSound{.lasts = Lasts::LongRelease, .group = 1, .reverb = true},
            BankSound{.group = 2, .limit = 2, .flags = 0x28},
        };

        m_bank = registry.add_bank(test::make_playable_bank(test::sounds::make_bank(kSounds)));
    }

    // Asks for `calls` things.
    void ask(int calls) {
        // Sounds the most, and every other kind of command.
        for (int n = 0; n < calls; ++n) {
            const auto number = static_cast<std::int32_t>(m_random() % 1000);

            switch (m_random() % 8) {
                case 0:
                    registry.stop(m_last);
                    break;
                case 1:
                    registry.set_params(m_last, 0x1F, {number, number % 360, 0, number});
                    break;
                case 2:
                    registry.set_reverb(number % 10, number * 30, number % 128, 60);
                    break;
                case 3:
                    registry.glide_reverb(number * 30, 10);
                    break;
                case 4:
                    registry.set_group_volume(static_cast<std::size_t>(number % 3), number);
                    registry.pause_groups(1u << (number % 3));
                    registry.continue_groups(7);
                    break;
                default:
                    m_last = registry.play(m_bank, number % 3, {0x400, -1, 0, 0});
                    break;
            }
        }

        registry.tick();
    }

    CommandLanes lanes;                // To the mixer.
    EventQueue events;                 // And back.
    test::StandInMixer mixer;          // Watched.
    Registry registry{lanes, events};  // The game thread's.

private:
    std::mt19937 m_random{1};  // The same every run.
    std::uint32_t m_bank = 0;  // Its sounds.
    std::uint32_t m_last = 0;  // The last sound played.
};

// Checks a minute of it, a save state among it: the guard ends the program if it sees anything.
void a_game_is_clean(Filter filter) {
    const auto game = std::make_unique<Game>(filter);
    std::vector<float> out(480);
    std::vector<std::uint8_t> state(kSnapshotBytes);
    float loudest = 0.0f;

    CHECK(game->registry.save_snapshot(state));

    // 5 ms at a time.
    for (int n = 0; n < 12'000; ++n) {
        game->ask(n % 3);
        game->mixer.render(out, n % 1000 > 950);
        loudest = std::max(loudest, std::ranges::max(out));

        // Starting afresh: every bank and the reverb go back.
        if (n % 3000 == 2999) {
            CHECK(game->registry.load_snapshot(state, test::make_playable_bank));
        }
    }

    CHECK(loudest > 0.1f);
}

#if defined(OPENRAC_KERNEL_REFUSES)

// The system calls the kernel refused, and the last one's number.
volatile std::sig_atomic_t g_refused = 0;
volatile std::sig_atomic_t g_refused_call = 0;

// The kernel's word that it refused one.
void refused(int /*signal*/, siginfo_t* info, void* /*context*/) {
    g_refused = g_refused + 1;
    g_refused_call = info->si_syscall;
}

// Has the kernel refuse this thread every system call, but for what ends a thread. For good.
bool refuse_all() {
    // Allows the calls numbered so; the rest raises SIGSYS.
    std::array<sock_filter, 8> code{{
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_exit, 5, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_rt_sigreturn, 4, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_rt_sigprocmask, 3, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_madvise, 2, 0),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_exit_group, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRAP),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    }};
    const sock_fprog filter{static_cast<unsigned short>(code.size()), code.data()};

    return prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0
           && prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &filter) == 0;
}

// Checks that a mixer's quanta ask the kernel for nothing: a system that has no such filter skips
// it.
void the_kernel_is_not_asked() {
    const auto game = std::make_unique<Game>(Filter::Clean);
    std::vector<float> out(480 * 200);
    struct sigaction action{};
    bool filtered = false;
    int in_the_mix = -1;
    int on_purpose = -1;

    action.sa_sigaction = &refused;
    action.sa_flags = SA_SIGINFO;
    sigaction(SIGSYS, &action, nullptr);
    game->ask(300);
    {
        const JoiningThread mixer([&] {
            filtered = refuse_all();

            // Without it there is nothing to see.
            if (!filtered) {
                return;
            }

            // A second, a quantum at a time.
            for (std::size_t n = 0; n < 200; ++n) {
                game->mixer.render(std::span(out).subspan(n * 480, 480));
            }

            in_the_mix = g_refused;
            syscall(SYS_getppid);
            on_purpose = g_refused;
        });
    }

    // A container may forbid the filter itself.
    if (!filtered) {
        std::puts("no filter for system calls here: not tested");
        return;
    }

    // On a failure, which one it was.
    if (in_the_mix != 0) {
        std::fprintf(stderr, "system call %d\n", static_cast<int>(g_refused_call));
    }

    CHECK(in_the_mix == 0);
    CHECK(on_purpose == 1);
}

#endif

// ---- The smallest numbers ----

// Returns half of the smallest number that is not tiny: 0 where tiny numbers are taken as 0.
float half_of_the_smallest() {
    // Volatile, so that the processor counts it here and not the compiler.
    volatile float smallest = std::numeric_limits<float>::min();

    return smallest * 0.5f;
}

// Returns whether this thread rounds to nearest. The C library's own word for it is about another
// part of the processor on Linux.
bool rounds_to_nearest() {
    // Volatile, as above. A third is a little less than the nearest float to it.
    volatile float three = 3.0f;

    return 1.0f / three == 1.0f / 3.0f;
}

// Checks the mode on a thread that rounds as the game's does: the audio's own while it is held, and
// the thread's again after it.
void the_mode_ends_with_the_object() {
    CHECK(half_of_the_smallest() != 0.0f);
    std::fesetround(FE_TOWARDZERO);
    {
        const AudioFloatMode mode;

        CHECK(half_of_the_smallest() == 0.0f);
        CHECK(rounds_to_nearest());
    }
    CHECK(half_of_the_smallest() != 0.0f && !rounds_to_nearest());
    std::fesetround(FE_TONEAREST);
}

// Returns a sound with a reverb of `type`, and `seconds` of the tail after it.
std::vector<float> a_tail(std::int32_t type, std::size_t seconds) {
    const auto game = std::make_unique<Game>();
    std::vector<float> out(seconds * 96'000);

    game->registry.set_reverb(type, 0x7FFF, 60, 100);
    CHECK(game->registry.play(1, 0, {0x400, -1, 0, 0}) != 0);

    // 5 ms at a time.
    for (std::size_t at = 0; at < out.size(); at += 480) {
        game->mixer.render(std::span(out).subspan(at, 480));
    }

    return out;
}

// Measures what taking tiny numbers as 0 changes, on every type's tail, long enough for all of it
// to die away. Prints it for docs/taunter/PROGRESS.md.
void what_the_mode_changes() {
    // 100 s: the longest tail falls by 60 dB in 2.9 s, and tiny is 760 dB down.
    constexpr std::size_t kSeconds = 100;
    std::size_t changed = 0;
    std::size_t first = std::numeric_limits<std::size_t>::max();
    float most = 0.0f;

    // Each type that has a tail.
    for (std::int32_t type = 1; type < 10; ++type) {
        const std::vector<float> was = a_tail(type, kSeconds);
        std::vector<float> is;

        {
            const AudioFloatMode flush;

            is = a_tail(type, kSeconds);
        }

        // Sample by sample.
        for (std::size_t n = 0; n < was.size(); ++n) {
            // Most are the same.
            if (was[n] != is[n]) {
                ++changed;
                first = std::min(first, n / 2);
                most = std::max(most, std::abs(was[n] - is[n]));
            }
        }

        std::vector<std::int16_t> was_heard(was.size());
        std::vector<std::int16_t> is_heard(is.size());

        // What a device of 16 bits gets.
        to_int16(was, was_heard);
        to_int16(is, is_heard);
        CHECK(was_heard == is_heard);
    }

    std::printf(
        "tiny numbers as 0: %zu of %zu samples differ, the first after %.1f s, by %g at most\n",
        changed,
        9 * kSeconds * 96'000,
        changed != 0 ? static_cast<double>(first) / 48'000.0 : 0.0,
        static_cast<double>(most)
    );
    // Far below what a float can hold beside a sound that is heard.
    CHECK(most < 1e-30f);
}

}  // namespace

// NOLINTNEXTLINE(bugprone-exception-escape): a test; an exception ends it, and ctest counts a failure
int main() {
    the_heap_is_seen();
#if defined(OPENRAC_GUARD_SEES_ALL)
    the_rest_is_seen();
#endif

    // With each way of reading a sample.
    for (const Filter filter : {Filter::Clean, Filter::Original}) {
        a_game_is_clean(filter);
    }

    the_mode_ends_with_the_object();
    what_the_mode_changes();
#if defined(OPENRAC_KERNEL_REFUSES)
    the_kernel_is_not_asked();
#endif

    return test::result();
}
