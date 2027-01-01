// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

/**
 * The test program of discdiff.py: one function's hand C against the disc's own instructions.
 *
 * discdiff.py writes `discdiff_case.inc` (the function's place, its parameters, what it calls),
 * compiles this file with it and links the C hostgen wrote from the hand C. Each trial fills the
 * same memory for both sides, runs the disc's instructions in the test-only EE interpreter
 * (tools/interpreter), then the C, and compares the result, main memory, the scratchpad, the
 * hardware registers, VU0's memory and every call out of the function with its arguments.
 *
 * With DISCDIFF_LINKED it is built once for a whole game and loads its cases, each a shared object
 * (discgate.py, tests/discdiff_linked.h); the runtime's own guest.cpp is linked in then, which finds
 * what a level's program moved as it does in the port.
 */

#include <algorithm>
#include <array>
#include <cfenv>
#include <csetjmp>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <string>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

#include "ps2/ee.h"
#include "ps2/memory.h"
#include "ps2/vu.h"

#ifdef DISCDIFF_LINKED
#include <dlfcn.h>
#include <sys/wait.h>

#include "discdiff_linked.h"
#include "openrac/ee.h"
#include "openrac/guest.h"
#include "ps2/fp.h"
#endif

// What the C's runtime headers expect of the program (runtime/include/openrac/guest.h).
extern "C" {
uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
#ifndef DISCDIFF_LINKED
uint32_t openrac_guest_sp, openrac_relocate_low, openrac_relocate_high, openrac_guest_last_entry;
unsigned long long openrac_guest_hi_args[4];
int openrac_guest_hi_pending;
unsigned long long openrac_guest_hi_result;
void* openrac_guest_last_fn;
extern unsigned char openrac_vu0[];
void openrac_ee_float_mode(int round_nearest, int keep_denormals);
#endif
char openrac_literal_is[4096];  // the numbers discdiff.py --search tries in the C, by literal
double openrac_literal[4096];
int openrac_no_result;  // the C only returned: it says nothing of the result (discdiff.py)

#ifndef DISCDIFF_LINKED
// Which place of a folded function a level takes is the loaded program's to say (runtime/guest.cpp):
// here only the function's own level is there, so its name's place.
uint32_t openrac_folded_address(
    const uint32_t* places, int count, uint32_t caller, uint32_t size, int k, uint32_t fallback
) {
    (void)places, (void)count, (void)caller, (void)size, (void)k;
    return fallback;
}
#endif
}

namespace {

constexpr uint32_t kRam = 0x02000000u;
#ifdef DISCDIFF_LINKED
constexpr uint32_t kStack = 0x01F80000u,
                   kStackLow = 0x01F60000u;  // as below, but every trial copies all of it
constexpr uint32_t kStatics = 0x01FA0000u;
#elif defined(DISCDIFF_HIGH_STACK)
constexpr uint32_t kStack = 0x01F80000u, kStackLow = 0x01F40000u;  // past Deadlocked's net.nostomp
constexpr uint32_t kStatics = 0x01FA0000u;  // where the C's function statics live
#else
constexpr uint32_t kStack = 0x01F00000u, kStackLow = 0x01EC0000u;
constexpr uint32_t kStatics = 0x01EA0000u;
#endif
#ifdef DISCDIFF_LINKED
constexpr bool kLinked = true;  // vectors by value as discdiff_words() has them
#else
constexpr bool kLinked = false;
#endif
constexpr uint32_t kStackArguments = 0x100u;  // the caller's frame: the arguments past the eighth
constexpr uint32_t kScratchpad = 0x70000000u, kScratchpadBytes = 0x4000u;
constexpr uint32_t kHardware = 0x10000000u, kHardwareBytes = 0x20000u;
constexpr uint32_t kVu0Memory = 0x11004000u, kVu0Bytes = 0x1000u;
#ifdef DISCDIFF_LINKED
constexpr uint32_t kArena = 0x01800000u, kArenaBytes = 0x00020000u;  // less, for many more cases
#else
constexpr uint32_t kArena = 0x01800000u, kArenaBytes = 0x00100000u;  // fresh in each trial
#endif
constexpr uint32_t kQuadResult =
    kArena + kArenaBytes - 0x100;  // where both sides put a vector they return
constexpr uint32_t kFromSpr = 0x1000D000u, kToSpr = 0x1000D400u;  // the scratchpad's DMA

/** A function outside the tested code: its address, its parameters' kinds and its result's. */
struct Callee {
    uint32_t at;
    const char* kinds;
    char result;
};

#ifdef DISCDIFF_LINKED
// The case, once it is loaded (load_case).
const discdiff_case* linked;
std::vector<Callee> CALLEES;
std::vector<std::array<uint32_t, 2>> RUN;
std::vector<uint32_t> CONSTANTS, GLOBALS, PATCHED;
std::vector<std::vector<std::pair<int, double>>> GROUPS;
std::vector<std::array<uint32_t, 2>> fixed;  // the programs' constants, from an address to another
std::vector<uint8_t> vu0_code;               // VU0's programs, from address 0
bool extremes;                               // floats the PS2 alone has among the inputs
#define NAME (linked->name)
#define ENTRY (linked->entry)
#define SIZE (linked->size)
#define KINDS (linked->kinds)
#define NARROW (linked->narrow)
#define ARGS (linked->args)
#define RESULT (linked->result)
#define OWN (linked->own)
#define DECOMPILED true
#define GUIDED true
uint32_t GP;
int LEVEL;

/** Whether an address holds a constant, or the case's own code, which no trial changes. */
bool is_constant(uint32_t at) {
    const auto within = [at](const std::array<uint32_t, 2>& r) {
        return at >= r[0] && at < r[1];
    };
    return std::any_of(fixed.begin(), fixed.end(), within)
           || std::any_of(RUN.begin(), RUN.end(), [at](const auto& r) { return at - r[0] < r[1]; });
}

[[maybe_unused]] double a_double(uint32_t bits) {
    float f;
    bits &= bits & 0x7F800000 ? ~0u : 0x80000000u;
    memcpy(&f, &bits, 4);
    return f;
}
#else
#include "discdiff_case.inc"
#endif
// After the case, which says whose C it is (DECOMPILED).
#include "discdiff_calls.h"

std::vector<Call> calls[2];  // the disc's, the C's
// For the decompilation's C the disc's side runs twice, with other junk in the registers the function did not set. What then
// differs is undefined in the original (an argument its C leaves out, which the callee's
// declaration has): it is not compared. The argument registers it is called with are the same both times,
// so an argument the C does not know of still shows.
std::vector<Call> again;
uint64_t result_again;
// A trial of the decompilation's C whose data led to an address no game pointer has: where the two
// sides agree it counts, where they differ it says nothing (the port has no such memory).
bool senseless;

template <typename... Args>
void say(const char* format, Args... args) {
    if (!senseless) {
        printf(format, args...);
    }
}

int side;
uint64_t rng = 0x9E3779B97F4A7C15ull, trial_seed;
sigjmp_buf escape;
volatile sig_atomic_t guarded;  // a side runs: a fault ends its trial, not the test

/** Starts a side's run, which may take so many seconds; 0: it is over. */
void guard(unsigned seconds) {
    guarded = seconds != 0;
    alarm(seconds);
}

uint64_t next64() {
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return rng;
}

uint32_t fbits(float f) {
    uint32_t b;
    memcpy(&b, &f, 4);
    return b;
}

// Helpers for a check's seed file: they write the memory both sides start from.

uint8_t* mem(uint32_t a) {
    return openrac_guest_base + a;
}

uint32_t rnd(uint32_t n) {
    return n ? static_cast<uint32_t>((next64() >> 11) % n) : 0;
}

float rndf(float lo, float hi) {
    return lo + (hi - lo) * static_cast<float>((next64() >> 11) & 0xFFFFFF) / 16777215.0f;
}

uint32_t arena(uint32_t align = 16) {
    return kArena + 0x1000 + (rnd(kArenaBytes - 0x4000) & ~(align - 1));
}

[[maybe_unused]] void W32(uint32_t a, uint32_t v) {
    memcpy(mem(a), &v, 4);
}

[[maybe_unused]] void W16(uint32_t a, uint32_t v) {
    memcpy(mem(a), &v, 2);
}

[[maybe_unused]] void W8(uint32_t a, uint32_t v) {
    *mem(a) = static_cast<uint8_t>(v);
}

[[maybe_unused]] void WF(uint32_t a, float v) {
    memcpy(mem(a), &v, 4);
}

[[maybe_unused]] uint32_t R32(uint32_t a) {
    uint32_t v;
    memcpy(&v, mem(a), 4);
    return v;
}

/** A word for the decompilation's C to branch on: a number its code compares with or one next to it, a
 *  small one, a pointer. */
uint32_t spice() {
#ifdef WIDE
    constexpr uint32_t small = 18;  // the players' slots of a wide room, and past them
#else
    constexpr uint32_t small = 8;
#endif

    switch (rnd(6)) {
        case 0:
        case 1:
            return CONSTANTS.empty() ? rnd(4) : CONSTANTS[rnd(CONSTANTS.size())] + rnd(3) - 1;
        case 2:
            return CONSTANTS.empty() ? rnd(4) : CONSTANTS[rnd(CONSTANTS.size())];
        case 3:
            return rnd(small);
        case 4:
            return arena();
        default:
            return rnd(2) ? 0 : fbits(rndf(-10, 10));
    }
}

/** A float of a wide spread: zeros, denormals, the EE's huge values, small and plain numbers. */
uint32_t pick_float() {
    static const uint32_t special[] =
        {0,
         0x80000000u,
         0x3F800000u,
         0xBF800000u,
         0x00000001u,
         0x007FFFFFu,
         0x7F800000u,
         0xFF800000u,
         0x7FFFFFFFu,
         0x7F7FFFFFu,
         0x00800000u,
         0x40490FDBu};

#ifdef DISCDIFF_LINKED
    if (!extremes) {
        return rnd(6) == 0 ? special[rnd(4)] : fbits(rnd(2) ? rndf(-2, 2) : rndf(-500, 500));
    }
#endif

    switch (rnd(8)) {
        case 0:
            return special[rnd(12)];
        case 1:
            return static_cast<uint32_t>(next64());
        case 2:
        case 3:
            return fbits(rndf(-1, 1));
        case 4:
            return fbits(rndf(-10, 10));
        default:
            return fbits(rndf(-1000, 1000));
    }
}

/**
 * One side's main memory, which knows the blocks written since watch(): they cannot be written until
 * the first write to each faults. A trial copies and compares those alone, not all 32 MB.
 */
struct Watched {
#ifdef DISCDIFF_LINKED
    static constexpr uint32_t kBlock = 4096;  // a page: the gate runs on x86-64 Linux
#else
    static constexpr uint32_t kBlock = 65'536;
#endif
    uint8_t* ram = nullptr;
    uint8_t* again = nullptr;  // the same memory where the C sees it a second time (kAbove)
    std::array<bool, kRam / kBlock> written{};

    void protect(size_t at, size_t bytes, int how) {
        mprotect(ram + at, bytes, how);

        if (again != nullptr) {
            mprotect(again + at, bytes, how);
        }
    }

    /** Starts over: no block is written. */
    void watch() {
        for (uint32_t b = 0; b < written.size(); ++b) {
            if (written[b]) {
                written[b] = false;
                protect(size_t{b} * kBlock, kBlock, PROT_READ);
            }
        }
    }

    /** Every block counts as written: a write through another segment's address does not fault here. */
    void all() {
        written.fill(true);
        protect(0, kRam, PROT_READ | PROT_WRITE);
    }

    /** Whether a fault was the first write to a block, which can now be written. */
    bool first_write(const void* at) {
        const auto* const p = static_cast<const uint8_t*>(at);
        const bool second = again != nullptr && p >= again && p < again + kRam;
        const auto offset =
            static_cast<uint64_t>(p - (second ? again : ram));  // huge when before it

        if (ram == nullptr || offset >= kRam || written[offset / kBlock]) {
            return false;
        }

        written[offset / kBlock] = true;
        protect(offset / kBlock * kBlock, kBlock, PROT_READ | PROT_WRITE);
        return true;
    }
};

Watched watched[2];  // the disc's, the C's

#ifdef WIDE
#include "discdiff_wide.h"
#endif

#ifdef SEED_FILE
#include SEED_FILE
#endif

#ifdef NO_RESULT  // the disc's code leaves the result's register as it was
constexpr bool kNoResult = true;
#else
constexpr bool kNoResult = false;
#endif

#ifndef TAKES_NOTHING  // a seed file names the functions whose arguments nobody reads
#define TAKES_NOTHING(at) false
#endif

#ifndef NOT_SET  // and the registers a call through a pointer leaves as they were
#define NOT_SET(at, k) false
#endif

#ifndef WRITES  // and what a call puts in the memory of the side it is on
#define WRITES(at, n, args, ram) (void)0
#endif

#include "discdiff_guide.h"

/** Any word; none that is a float only the PS2 has, but where those are asked for. */
uint32_t any_word() {
    const uint32_t word = static_cast<uint32_t>(next64());
#ifdef DISCDIFF_LINKED
    return extremes || (word & 0x7F800000u) < 0x50000000u ? word : word & 0x8FFFFFFFu;
#else
    return word;
#endif
}

/** An argument of a kind (discdiff.py --args). */
uint32_t pick(char kind) {
    if (DECOMPILED && (kind == '?' || kind == 'i') && rnd(3) == 0) {
        return spice();
    }

    switch (kind) {
        case 'p':
            return arena();
        case 'i':
            return rnd(8) ? rnd(12) : rnd(600) - 100;
        case 'w':
            return any_word();
        case 'f':
            return pick_float();
        default:
            return rnd(3) == 0 ? arena() : rnd(2) ? rnd(600) - 100 : any_word();
    }
}

/** What the `n`th call returns: the same on both sides. */
uint32_t result_of(uint32_t at, size_t n, char kind) {
    if (const auto given = guide.results.find(n); given != guide.results.end()) {
        return given->second;
    }

    const uint64_t save = rng;
    fenv_t mode;  // the two sides call with other rounding modes
    fegetenv(&mode);
    fesetround(FE_TOWARDZERO);
    rng = trial_seed ^ (at * 0x9E3779B97F4A7C15ull) ^ (n * 0xD1342543DE82EF95ull) ^ 0x1234567;
    next64();
    next64();
#ifdef RETURNS
    const uint32_t v = RETURNS(at, n, kind);
#else
    const uint32_t v = kind == 'f' ? fbits(rndf(-10, 10))
#ifdef DISCDIFF_LINKED
                       : rnd(8) != 0
                               && std::binary_search(
                                   linked->pointers, linked->pointers + linked->pointer_count, at
                               )
                           ? (rnd(6) == 0 ? 0 : arena())
#endif
                       : DECOMPILED && rnd(3) == 0 ? spice()
                       : rnd(3) == 0               ? 0
                       : rnd(2)                    ? rnd(8)
                                                   : arena();
#endif
    rng = save;
    fesetenv(&mode);
    guide.gave(n, v);
    return v;
}

bool lanes_apart =
    false;  // whether the disc's second run starts with other vector registers than its first

/**
 * A call's results in memory, where discgate.py asks for them: the same on both sides, a vector at an address a
 * vector can have, else a word. Only what is in the caller's own frame: without them the C reads its frame's junk
 * there, and the disc's code what its frame held before.
 */
void fill_locals(uint32_t at, size_t n, const std::vector<uint32_t>& args, uint8_t* ram) {
    for (size_t i = 0; filling && i < args.size(); ++i) {
        if (!is_local(args[i]) || (args[i] & 3) != 0) {
            continue;
        }

        for (uint32_t w = 0; w < (args[i] % 16 == 0 ? 4u : 1u); ++w) {
            uint32_t mix = static_cast<uint32_t>(
                at * 0x9E3779B1u + n * 0x85EBCA6Bu + i * 0xC2B2AE35u + w * 0x27D4EB2Fu
            );
            mix ^= mix >> 15;
            const float value =
                static_cast<float>(static_cast<int32_t>(mix % 4097u)) / 256.0f - 8.0f;  // exact
            memcpy(ram + args[i] + 4 * w, &value, 4);
        }
    }
}

#ifdef DISCDIFF_LINKED
/** How two words differ: what the port's floats cannot hold is told apart from what is wrong. */
enum Difference {
    kSameWord,
    kHuge,  // the PS2's largest number, the host's largest
    kLastPlace,
    kLane,  // the fourth word of a vector whose other three agree: an operation on x, y and z leaves it unset
    kNan,  // the C has a NaN or an infinity
    kWrong
};

Difference difference(uint32_t disc, uint32_t c) {
    const uint32_t a = disc & 0x7FFFFFFFu, b = c & 0x7FFFFFFFu;

    if (disc == c || (disc != 0 && disc == below(c))) {
        return kSameWord;
    }

    if (a == 0 && b == 0) {
        return kLastPlace;  // the sign of a zero
    }

    if (disc == GP && c == 0) {
        return kHuge;  // $gp, which the port has none of: its code never reads the copy
    }

    if ((disc ^ c) >> 31 == 0 && a >= 0x7F7FFFFFu
        && (b >= 0x7F7FFFC0u && b <= 0x7F800000u || b == 0x7FFFFFFFu)) {
        return kHuge;
    }

    if (b >= 0x7F800000u && b != 0x7FFFFFFFu && c < 0xFFFF0000u) {
        return kNan;  // (0xFFFF.... is a small negative number)
    }

    const bool plain = a >= kRam && b >= kRam;  // no address
    return plain && (disc ^ c) >> 31 == 0 && (a > b ? a - b : b - a) <= 64 ? kLastPlace : kWrong;
}

Difference worst;                // of the latest comparison
unsigned seen;                   // every kind of difference this trial had, a bit each
std::vector<uint8_t> again_ram;  // the first run's main memory, where it wrote
std::array<bool, kRam / Watched::kBlock> again_written{};
std::vector<uint8_t> again_scratchpad;
uint32_t back_disc[4], back_c[4], back_again[4];  // the results
int back_words;
const uint8_t* at_start;  // main memory as the trial found it

/** Whether the first three words of a quadword are the same numbers on both sides, and floats. */
bool three_agree(const uint8_t* disc, const uint8_t* c) {
    for (int i = 0; i < 3; ++i) {
        uint32_t x, y;
        memcpy(&x, disc + 4 * i, 4);
        memcpy(&y, c + 4 * i, 4);

        if (difference(x, y) > kLastPlace
            || ((x & 0x7FFFFFFFu) != 0 && (x & 0x7FFFFFFFu) < 0x20000000u)) {
            return false;
        }
    }

    return true;
}

/** Notes a difference; true when it counts as one. */
bool differ(uint32_t disc, uint32_t c) {
    const Difference d = difference(disc, c);
    worst = std::max(worst, d);
    seen |= 1u << d;
    return d > kHuge;
}
#endif

/** Copies the blocks that either side wrote (or one side did) from one memory to another. */
void copy_written(uint8_t* to, const uint8_t* from, bool of_disc, bool of_c) {
    for (uint32_t b = 0; b < watched[0].written.size(); ++b) {
        if ((of_disc && watched[0].written[b]) || (of_c && watched[1].written[b])) {
            memcpy(
                to + size_t{b} * Watched::kBlock,
                from + size_t{b} * Watched::kBlock,
                Watched::kBlock
            );
        }
    }
}

void on_signal(int s, siginfo_t* info, void*) {
    if (s == SIGSEGV
        && (watched[0].first_write(info->si_addr) || watched[1].first_write(info->si_addr))) {
        return;
    }

    // Between runs `escape` leads back into one that is over, which would fault and print again for ever.
    if (!guarded) {
        fflush(stdout);
        _exit(3);
    }

    siglongjmp(escape, s);
}

/**
 * Prints where two memories differ (six words of it) and returns how many words do. Of main memory
 * (base 0) only what a side wrote can: both start the same.
 */
int differs(
    const char* what, const uint8_t* disc, const uint8_t* c, uint32_t base, uint32_t bytes
) {
    int n = 0;

    for (uint32_t i = 0; i < bytes; i += 4) {
        const uint32_t at = base + i;
        const uint32_t block = i / Watched::kBlock;

        if (base == 0 && !watched[0].written[block] && !watched[1].written[block]) {
            i += Watched::kBlock - 4;
            continue;
        }

        if (i % Watched::kBlock == 0 && bytes - i >= Watched::kBlock
            && memcmp(disc + i, c + i, Watched::kBlock) == 0) {
            i += Watched::kBlock - 4;
            continue;
        }

        // The stack below the caller's is dead once the call returns.
        if (memcmp(disc + i, c + i, 4) == 0
            || (base == 0 && at >= kStackLow && at < kStack + kStackArguments)) {
            continue;
        }

#ifdef VU0_RANDOM
        // A vector's fourth word is what the caller's registers held (the C has its own, from 0x01FA0000).
        // The hit records' +50 to +7F, a triangle's corners, are set by some kinds of hit only; no code loads them.
        if (base == 0
            && (at % 16 == 12 || at - 0x01FA0000u < 0x40 || at - 0x00239790u < 0x30
                || at - 0x0023EB90u < 0x30)) {
            continue;
        }
#endif

        uint32_t x, y;
        memcpy(&x, disc + i, 4);
        memcpy(&y, c + i, 4);
#ifdef DISCDIFF_LINKED
        // What the original itself leaves to chance: its two runs differ there.
        const uint8_t* const first = base == 0 && again_written[block] ? &again_ram[i]
                                     : base == kScratchpad             ? &again_scratchpad[i]
                                                                       : disc + i;

        if (memcmp(first, disc + i, 4) != 0 || (is_local(x) && is_local(y))) {
            continue;
        }

        // An address the disc's code forms itself does not come of the trial's data: where the C has put something
        // else in its place, the trial counts, however senseless the pointers it went through.
        if (senseless && base == 0
            && std::binary_search(linked->formed, linked->formed + linked->formed_count, x)
            && memcmp(&y, at_start + i, 4) != 0) {
            senseless = false;
        }

        if (at % 16 == 12 && difference(x, y) == kWrong && three_agree(disc + i - 12, c + i - 12)) {
            worst = std::max(worst, kLane);
            seen |= 1u << kLane;
        } else if (!differ(x, y)) {
            continue;
        }
#endif

        if (n++ < 6) {
            say("  %s at %08x: disc %08x, C %08x\n", what, at, x, y);
        }
    }

    return n;
}

/** The first and last address of the routines that run for real. */
uint32_t run_start() {
    uint32_t start = UINT32_MAX;

    for (const auto& r : RUN) {
        start = std::min(start, r[0]);
    }

    return start;
}

uint32_t run_end() {
    uint32_t end = 0;

    for (const auto& r : RUN) {
        end = std::max(end, r[0] + r[1]);
    }

    return end;
}

/** The words that are no code of the case: reaching one is a call out. */
std::vector<uint8_t> outside_of_run() {
    std::vector<uint8_t> marks(kRam / 4, 1);

    for (const auto& r : RUN) {
        memset(&marks[r[0] / 4], 0, r[1] / 4);
    }

    return marks;
}

/** The disc's side: the interpreter, its memories and the hardware registers it sees. */
struct Disc {
    ps2::GuestMemory memory;
    std::vector<uint8_t> micro = std::vector<uint8_t>(kVu0Bytes),
                         vu_data = std::vector<uint8_t>(kVu0Bytes);
    std::vector<uint8_t> hardware = std::vector<uint8_t>(kHardwareBytes);
    ps2::Vu vu0{ps2::Vu::Memory{micro.data(), kVu0Bytes, vu_data.data(), kVu0Bytes}};
    ps2::Ee ee{memory, vu0};
    std::vector<uint8_t> outside = outside_of_run(),
                         cover = std::vector<uint8_t>((run_end() - run_start()) / 4 + 1);
    std::map<uint32_t, const Callee*> callees;
    const std::vector<uint8_t> elsewhere = outside;  // without the marks on the function's own code
#ifdef WIDE
    Edits edits;
#endif
    bool lost = false;
    bool wild = false;  // it read or wrote where the console has nothing: senseless data
    uint64_t junk = 1;  // what the registers that say nothing are filled from

    uint64_t next_junk() {
        junk ^= junk << 13;
        junk ^= junk >> 7;
        junk ^= junk << 17;
        return junk;
    }

    void spoil();
    Disc();
    uint8_t* hardware_at(uint32_t p);
    void write(uint32_t p, uint64_t v, unsigned bytes);
    void scratchpad_dma(uint32_t channel, uint32_t control);
    bool call(uint32_t at);
    bool run(const uint32_t* args);
    size_t reached() const;
    size_t whole() const;
};

/** What a call leaves in the registers a callee need not keep: junk. */
void Disc::spoil() {
    const auto general = [this] {
        return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(next_junk())));
    };

    for (int i = 2; i < 26; ++i) {
        if (i < 16 || i > 23) {
            ee.gpr[i].lo = general();
        }
    }

    for (int i = 0; i < 20; ++i) {
        ee.fpr[i] = static_cast<uint32_t>(next_junk() >> 9) & 0x42FFFFFFu;
    }
}

/** Answers the call the disc's code makes to a function outside the tested code. */
bool Disc::call(uint32_t at) {
    std::vector<uint32_t> args;
    char kind = 'w';

    if (const auto c = callees.find(at); c != callees.end()) {
        int general = 4, single = 12, on_stack = 0;
        kind = c->second->result;

        for (const char* k = c->second->kinds; *k != '\0'; ++k) {
#ifdef DISCDIFF_LINKED
            if (*k == 'y') {
                on_stack += single++ >= 20;
                continue;
            }

            if (*k == 'x' || *k == 'z') {
                on_stack += general++ >= 12;
                continue;
            }

            if (*k == 'q' || *k == 'd' || *k == 'o') {
                uint64_t both[2];

                if (general < 12) {
                    both[0] = ee.gpr[general].lo;
                    both[1] = ee.gpr[general++].hi;
                } else {
                    memcpy(
                        both, memory.ram(static_cast<uint32_t>(ee.gpr[29].lo) + 8 * on_stack++), 16
                    );
                }

                for (int i = 0; i < (*k == 'o' ? 4 : 2); ++i) {
                    args.push_back(static_cast<uint32_t>(both[i / 2] >> (32 * (i & 1))));
                }

                continue;
            }
#endif
#ifdef DISCDIFF_LINKED
            const auto narrowed = [&](uint32_t word) {
                if (*k == 'p') {
                    addresses.at(word);
                }

                discdiff_words(*k, word, &word);
                return word;
            };
#else
            const auto narrowed = [](uint32_t word) {
                return word;
            };
#endif
            // Eight of each kind are in registers, the rest in the caller's frame, 8 bytes each.
            if (*k
                == 'o') {  // a vector: its four words as one, as the C's stub has them (discdiff.py)
                const uint64_t both = ee.gpr[general].lo ^ ee.gpr[general].hi;
                args.push_back(static_cast<uint32_t>(both ^ both >> 32));
                ++general;
            } else if (*k == 'f' ? single < 20 : general < 12) {
                args.push_back(
                    *k == 'f'   ? ee.fpr[single++]
                    : *k == 'd' ? static_cast<uint32_t>(ee.gpr[general++].lo >> 32)
                                : narrowed(static_cast<uint32_t>(ee.gpr[general++].lo))
                );
            } else {
                uint32_t word;
                const uint32_t at_word = 8 * on_stack++ + (*k == 'd' ? 4 : 0);
                memcpy(&word, memory.ram(static_cast<uint32_t>(ee.gpr[29].lo) + at_word), 4);
                args.push_back(narrowed(word));
            }
        }
    }

    // An address that is no function's: every argument register, of which the C's call says what counts.
    const bool open = callees.find(at) == callees.end() && !TAKES_NOTHING(at);
    std::vector<uint32_t> registers;

    for (int i = 0; open && i < 24; ++i) {
        registers.push_back(
            i < 8    ? static_cast<uint32_t>(ee.gpr[4 + i].lo)
            : i < 16 ? static_cast<uint32_t>(ee.gpr[i - 4].lo >> 32)
                     : ee.fpr[i - 4]
        );
    }

    if (calls[0].size() > 100'000) {
        lost = true;
        ee.stop();
    }

    if (TAKES_NOTHING(at)) {
        args.clear();
    }

    const uint32_t v = result_of(at, calls[0].size(), kind);
    WRITES(at, calls[0].size(), args, memory.ram(0));
    const std::vector<uint32_t> given = args;
    note(calls[0], at, std::move(open ? registers : args), memory.ram(0), open ? "?" : "");
    fill_locals(at, calls[0].size(), given, memory.ram(0));

    if (DECOMPILED) {
        spoil();
    }

#ifdef DISCDIFF_LINKED
    if (strchr("qdoBbHh", kind) != nullptr) {
        uint32_t words[4] = {};
        const int count = discdiff_words(kind, v, words);
        ee.gpr[2].lo = count == 1 ? static_cast<uint64_t>(int64_t{static_cast<int32_t>(words[0])})
                                  : words[0] | uint64_t{words[1]} << 32;

        if (kind == 'o') {
            ee.gpr[2].hi = words[2] | uint64_t{words[3]} << 32;
        }

        return true;
    }

#endif

    if (callees.find(at) == callees.end()) {
        ee.fpr[0] = v;  // the case does not know what it returns: the same in both registers
    }

    if (kind == 'f') {
        ee.fpr[0] = v;
    } else if (kind == 'o') {
        const uint32_t q[4] = {v, v ^ 0x00400000u, v ^ 0x80000000u, v};
        memcpy(&ee.gpr[2].lo, q, 8);
        memcpy(&ee.gpr[2].hi, q + 2, 8);
    } else if (kind == 'd') {
        const double number = a_double(v);
        memcpy(&ee.gpr[2].lo, &number, 8);
    } else if (kind != 'v' || !DECOMPILED) {
        ee.gpr[2].lo = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v)));
    }

    return true;
}

uint8_t* Disc::hardware_at(uint32_t p) {
    if (p >= kHardware && p + 16 <= kHardware + kHardwareBytes) {
        return &hardware[p - kHardware];
    }

    return p >= kVu0Memory && p < kVu0Memory + kVu0Bytes ? &vu_data[p - kVu0Memory] : nullptr;
}

/** The scratchpad's DMA copies at once: the hand C has a loop there, and no register writes. */
void Disc::scratchpad_dma(uint32_t channel, uint32_t control) {
    static bool said = false;
    uint8_t* registers = &hardware[channel - kHardware];
    uint32_t address, count, scratchpad;
    memcpy(&address, registers + 0x10, 4);
    memcpy(&count, registers + 0x20, 4);
    memcpy(&scratchpad, registers + 0x80, 4);
    count &= 0xFFFF;

    if (((control >> 2) & 3) != 0 && !said) {
        printf("  note: a scratchpad DMA in mode %u is not modelled\n", (control >> 2) & 3);
        said = true;
    }

    for (uint32_t i = 0; i < count; ++i) {
        uint8_t* ram = memory.ram((address + 16 * i) & ~15u);
        uint8_t* spr = memory.scratchpad((scratchpad + 16 * i) & ~15u);
        memcpy(channel == kFromSpr ? ram : spr, channel == kFromSpr ? spr : ram, 16);
    }

    const uint32_t zero = 0;
    control &= ~0x100u;
    address += 16 * count;
    scratchpad += 16 * count;
    memcpy(registers, &control, 4);
    memcpy(registers + 0x10, &address, 4);
    memcpy(registers + 0x20, &zero, 4);
    memcpy(registers + 0x80, &scratchpad, 4);
}

void Disc::write(uint32_t p, uint64_t v, unsigned bytes) {
    if (uint8_t* q = hardware_at(p)) {
        memcpy(q, &v, bytes);
    } else {
        wild = true;
    }

    if ((p == kFromSpr || p == kToSpr) && (v & 0x100) != 0) {
        scratchpad_dma(p, static_cast<uint32_t>(v));
    }
}

Disc::Disc()
#ifdef WIDE
    : edits(ee, memory, outside)
#endif
{
    for (const Callee& c : CALLEES) {
        callees[c.at] = &c;
    }

    for (const auto& r : RUN) {
        memset(&outside[r[0] / 4], GUIDED, GUIDED ? r[1] / 4 : 0);
    }

#ifdef DISCDIFF_LINKED
    std::copy(vu0_code.begin(), vu0_code.end(), micro.begin());
#endif
    ee.cover = cover.data();
    ee.cover_base = run_start();
    ee.cover_bytes = run_end() - run_start();
    ee.native_marks = outside.data();
    ee.on_native = [this](uint32_t at) {
#ifdef WIDE
        edits.step(at);
#endif

        if (at < kRam && elsewhere[at / 4] == 0) {
            uint32_t op;
            memcpy(&op, memory.ram(at), 4);
            guide.step(ee, memory, op);
            return false;
        }

        return call(at);
    };
    ee.on_read = [this](uint32_t p, unsigned bytes) {
        uint64_t v = 0;

        if (const uint8_t* q = hardware_at(p)) {
            memcpy(&v, q, bytes);
        } else {
            wild = true;
        }

        return v;
    };
    ee.on_write = [this](uint32_t p, uint64_t v, unsigned bytes) {
        write(p, v, bytes);
    };
    ee.on_write128 = [this](uint32_t p, uint64_t lo, uint64_t hi) {
        if (uint8_t* q = hardware_at(p)) {
            memcpy(q, &lo, 8);
            memcpy(q + 8, &hi, 8);
        }
    };
}

/** Runs the disc's function; false for senseless input: it never returned, or wrote over its own code. */
bool Disc::run(const uint32_t* args) {
    // Random data makes the decompilation's functions loop for ever more often than hand C's own seeds.
#ifndef LONGEST  // a seed file can give a long loop more
#define LONGEST (DECOMPILED ? 400'000 : 3'000'000)
#endif
    constexpr uint64_t longest = LONGEST;

    // Registers the function may not count on hold junk: C that depends on one differs. The
    // argument registers past its parameters hold the same both times (see `again`).
    const uint64_t save = rng;
#ifdef DISCDIFF_LINKED
    addresses.start(args);
#endif

    if (DECOMPILED) {
        rng = trial_seed ^ 0x5DEECE66Dull;
    }

    for (int i = 1; i < 32; ++i) {
        const bool argument = !DECOMPILED || (i >= 4 && i < 12);
        const uint64_t low = argument ? next64() : next_junk();
        const uint64_t high = argument ? next64() : next_junk();
        ee.gpr[i] = {static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(low))), high};
    }

    for (int i = 0; i < 32; ++i) {
        ee.fpr[i] = !DECOMPILED || (i >= 12 && i < 20)
                        ? fbits(rndf(-100, 100))
                        : static_cast<uint32_t>(next_junk() >> 9) & 0x42FFFFFFu;
    }

    if (DECOMPILED) {
        rng = save;
    }

#if defined(VU0_PACKET)                                                                            \
    && !defined(                                                                                   \
        NO_VU0_PROGRAMS                                                                            \
    )  // (a seed file can leave them out: what they keep in VU0's memory is no result)
    memcpy(micro.data() + VU0_ADDRESS, mem(VU0_PACKET), VU0_BYTES);  // the game's own programs
#endif
    ee.facc = 0;
    ee.gpr[29] = {kStack, 0};
    ee.gpr[28] = {GP, 0};

    for (int i = 0, general = 4, single = 12, on_stack = 0; KINDS[i] != '\0'; ++i) {
        // A 64-bit one fills its register or slot, sign-extended as the C has it; the rest of a word's slot is junk.
        int64_t wide = static_cast<int32_t>(args[i]);
#ifdef DISCDIFF_LINKED
        uint32_t words[4] = {};
        const int count = discdiff_words(KINDS[i], args[i], words);

        if (count > 1) {
            wide = static_cast<int64_t>(words[0] | uint64_t{words[1]} << 32);
        }

        if (count == 4 && general < 12) {
            ee.gpr[general].hi = words[2] | uint64_t{words[3]} << 32;
        }
#else
        const double number = a_double(args[i]);

        if (KINDS[i] == 'd') {
            memcpy(&wide, &number, 8);
        }
#endif

        if (KINDS[i] == 'f' ? single == 20 : general == 12) {
            const size_t bytes = KINDS[i] == 'q' || KINDS[i] == 'd' ? 8 : 4;
            memcpy(memory.ram(kStack + 8 * on_stack++), &wide, bytes);
        } else if (KINDS[i] == 'f') {
            ee.fpr[single++] = args[i];
        } else if (KINDS[i] == 'o' && !kLinked) {  // the vector at the argument's address
            memcpy(&ee.gpr[general].lo, mem(args[i] & ~15u), 8);
            memcpy(&ee.gpr[general++].hi, mem((args[i] & ~15u) + 8), 8);
        } else {
            ee.gpr[general++].lo = static_cast<uint64_t>(wide);
        }
    }

#ifdef WIDE
    rooms.start();
    edits.after.clear();
    uint8_t* const own = openrac_guest_base;
#endif
    lost = ee.lost = false;
    const std::vector<uint8_t> before = cover;
    bool returned = false;

    if (sigsetjmp(escape, 1) == 0) {
        guard(20);
        const auto c = ee.begin_call(ENTRY);
        returned = ee.run_call(longest);
        ee.end_call(c);
    }

    guard(0);

    if (RESULT == 'o' && !kLinked) {
        memcpy(memory.ram(kQuadResult), &ee.gpr[2].lo, 8);
        memcpy(memory.ram(kQuadResult + 8), &ee.gpr[2].hi, 8);
        ee.gpr[2] = {0, 0};
    }

#ifdef WIDE
    openrac_guest_base = own;
    edits.step(ps2::Ee::kReturnAddress);  // what a site in the return's delay slot left
#endif

    for (const auto& r : RUN) {
        lost |= memcmp(memory.ram(r[0]), mem(r[0]), r[1]) != 0;
    }

    if (!returned || lost || ee.lost) {
        std::copy(before.begin(), before.end(), cover.begin());
        return false;
    }

    return true;
}

/** What the trials have run so far: instructions, and sites past the game's slots. */
size_t Disc::reached() const {
    size_t n = std::count(cover.begin(), cover.end(), 1);
#ifdef WIDE
    n += edits.moved.size() - std::count(edits.moved.begin(), edits.moved.end(), 0u);
#endif
    return n;
}

/** What there is to run. */
size_t Disc::whole() const {
    size_t n = 0;

    for (const auto& r : RUN) {
        n += r[1] / 4;
    }

#ifdef WIDE
    n += EDITS.size();
#endif
    return n;
}

/** Fills what changes from trial to trial: the arena, the scratchpad, VU0, the hardware (idle). */
void fill(Disc& disc) {
    // Every other trial has pointers among the numbers, for code that follows them.
    const bool pointers = DECOMPILED && rnd(2) != 0;

    const auto word = [&] {
        return pointers && rnd(2)          ? arena()
               : DECOMPILED && rnd(3) == 0 ? spice()
               : rnd(2)                    ? fbits(rndf(-100, 100))
               : rnd(4)                    ? rnd(64)
                                           : any_word();
    };

#ifdef DISCDIFF_LINKED
    // Words made once for a case, with pointers and without; a trial takes them from another place on. Making them
    // anew was most of a trial's time.
    static std::vector<uint32_t> made[2];
    std::vector<uint32_t>& words = made[pointers];
    constexpr uint32_t count = kArenaBytes / 4;

    while (words.size() < 2 * count) {
        words.push_back(word());
    }

    memcpy(mem(kArena), &words[4 * rnd(count / 4)], kArenaBytes);
#else
    for (uint32_t i = 0; i < kArenaBytes; i += 4) {
        W32(kArena + i, word());
    }
#endif

    // The globals its code names: other values in most trials, those of the disc's data in the rest.
    for (const uint32_t at : GLOBALS) {
        for (uint32_t i = 0; rnd(4) && i < 32; i += 4) {
#ifdef DISCDIFF_LINKED
            // (A switch's table, which lies among the globals, holds places of the function's own code.)
            if (is_constant((at & ~3u) + i) || R32((at & ~3u) + i) - ENTRY < SIZE) {
                break;
            }
#endif
            W32((at & ~3u) + i, spice());
        }
    }

    for (uint32_t i = 0; i < kScratchpadBytes; i += 4) {
        W32(kScratchpad + i, rnd(2) ? fbits(rndf(-100, 100)) : any_word());
    }

    // One word all over the dead stack: a local variable read before it is set is the same on both
    // sides, wherever each has it.
    const uint32_t unset = !DECOMPILED ? 0 : rnd(2) ? fbits(rndf(-10, 10)) : rnd(16);
    stack_unset = unset;

    for (uint32_t p = kStackLow; DECOMPILED && p < kStack; p += 4) {
        W32(p, unset);
    }

#ifdef WIDE
    rooms.fill();
#endif
    memset(mem(kHardware), 0, kHardwareBytes);

    for (uint32_t i = 0; i < kVu0Bytes; i += 4) {
        W32(kVu0Memory + i, fbits(rndf(-10, 10)));
    }

    for (int i = 1; i < 32; ++i) {
        for (int c = 0; c < 4; ++c) {
            disc.vu0.vf[i][c] = fbits(rndf(-100, 100));
        }
    }

    disc.vu0.vf[0] = {0, 0, 0, 0x3F800000u};

    for (int i = 1; i < 16; ++i) {
        disc.vu0.vi[i] = static_cast<uint16_t>(rnd(256));
    }

    for (uint32_t& a : disc.vu0.acc) {
        a = fbits(rndf(-100, 100));
    }

    disc.vu0.q = fbits(rndf(-10, 10));
    disc.vu0.clip = disc.vu0.mac = disc.vu0.status = 0;
}

#ifdef DISCDIFF_LINKED
/** Whether a word of the results differs, a vector's fourth told apart as in a call. */
bool result_differs(int i) {
    if (i == 3 && difference(back_disc[3], back_c[3]) == kWrong
        && three_agree(
            reinterpret_cast<const uint8_t*>(back_disc), reinterpret_cast<const uint8_t*>(back_c)
        )) {
        seen |= 1u << kLane;
        return true;
    }

    return differ(back_disc[i], back_c[i]);
}
#endif

/** Compares what the two sides left; prints the differences and returns how many there are. */
int compare(Disc& disc, uint64_t result) {
    int n = 0;
    const uint64_t v0 = disc.ee.gpr[2].lo;
    const uint64_t back = RESULT == 'f'                    ? disc.ee.fpr[0]
                          : RESULT == 'q' || RESULT == 'd' ? v0
                                                           : static_cast<uint32_t>(v0);
    const bool same_result =
#ifdef DISCDIFF_LINKED
        true ? true :
#endif
        RESULT == 'v' || kNoResult ? true
        : openrac_no_result        ? true
        : back != result_again     ? true
        : RESULT == 'f'            ? static_cast<uint32_t>(result) == disc.ee.fpr[0]
        : RESULT == 'q' || RESULT == 'd'
            ? result == v0
            : static_cast<uint32_t>(result) == static_cast<uint32_t>(v0);

#ifdef DISCDIFF_LINKED
    for (int i = 0; i < back_words && !openrac_no_result; ++i) {
        if (back_disc[i] == back_again[i] && !(is_local(back_disc[i]) && is_local(back_c[i]))
            && result_differs(i)) {
            say("  result word %d: disc %08x, C %08x\n", i, back_disc[i], back_c[i]);
            n++;
        }
    }
#endif

    if (!same_result) {
        say("  result: disc %llx, C %llx\n",
            static_cast<unsigned long long>(RESULT == 'f' ? disc.ee.fpr[0] : v0),
            static_cast<unsigned long long>(result));
        n++;
    }

    for (size_t i = 0; i < calls[0].size() || i < calls[1].size(); ++i) {
        const bool both = i < calls[0].size() && i < calls[1].size();

        std::vector<bool> undefined;

        for (size_t k = 0; both && k < calls[0][i].args.size(); ++k) {
            undefined.push_back(calls[0][i].args[k] != again[i].args[k]);
        }

#ifdef DISCDIFF_LINKED
        worst = kSameWord;
#endif

        if (both && same_call(calls[0][i], calls[1][i], undefined)) {
            continue;
        }

#ifdef DISCDIFF_LINKED
        if (worst <= kHuge) {
            seen |= 1u << kWrong;  // another function, or none
        }
#endif

        for (int s = 0; s < 2; ++s) {
            say("  call %zu, %s:", i, s ? "C" : "disc");

            if (i < calls[s].size()) {
                say(" %08x(", calls[s][i].at);

                // (To no function: the registers the C's call sets.)
                const std::string& open = i < calls[1].size() ? calls[1][i].open : calls[s][i].open;

                for (size_t k = 0; k < calls[s][i].args.size(); ++k) {
                    if (calls[s][i].open.empty() || (k < 8 && k < open.size() && open[k] != ' ')
                        || (k >= 16 && k - 8 < open.size() && open[k - 8] != ' ')) {
                        say(" %x", calls[s][i].args[k]);
                    }
                }

                say(" )");

                for (const uint32_t v :
                     calls[s][i].open.empty() ? calls[s][i].locals : std::vector<uint32_t>()) {
                    say(" [%x]", v);
                }
            }

            say("\n");
        }

        n++;
#ifdef DISCDIFF_LINKED
        // What the port's floats round, or a word nobody set, says nothing of the calls after.
        if (both && (worst == kLastPlace || worst == kLane)) {
            continue;
        }
#endif
        break;
    }

    // The scratchpad channels' registers are the copy's own.
    memcpy(mem(kFromSpr), &disc.hardware[kFromSpr - kHardware], 0x500);
    n += differs("RAM", disc.memory.ram(0), openrac_guest_base, 0, kRam);
    n += differs(
        "scratchpad", disc.memory.scratchpad(0), mem(kScratchpad), kScratchpad, kScratchpadBytes
    );
    n += differs("hardware", disc.hardware.data(), mem(kHardware), kHardware, kHardwareBytes);
    n += differs("VU0 memory", disc.vu_data.data(), mem(kVu0Memory), kVu0Memory, kVu0Bytes);

    return n;
}

#ifndef DISCDIFF_LINKED
/** Main memory before the trials: random words and floats, with the disc's programs over them. */
bool load(int argc, char** argv) {
    uint8_t* ram = openrac_guest_base;

    for (uint32_t i = 0; i < kRam; i += 4) {
        W32(i, i % 12 == 0 ? fbits(rndf(-100, 100)) : any_word());
    }

    // Records of address, size and bytes (discdiff.py's image and patch files).
    for (int i = 3; i < argc; ++i) {
        FILE* f = fopen(argv[i], "rb");
        uint32_t head[2];

        while (f != nullptr && fread(head, 4, 2, f) == 2) {
            if (head[0] > kRam || head[1] > kRam - head[0]
                || fread(ram + head[0], 1, head[1], f) != head[1]) {
                return false;
            }
        }

        if (f == nullptr) {
            return false;
        }

        fclose(f);
    }

    return true;
}
#endif

#ifdef DISCDIFF_LINKED
/** The level's functions and what they take; the loaded case is described in `linked`. */
struct Gate {
    int trials = 200, seconds = 8;
    uint64_t seed = 1;
    uint32_t low = 0, high = 0, text = 0, text_bytes = 0;
    std::map<int, std::string> programs;
    std::vector<std::string> names;  // kept: the runtime's tables point at them
    std::map<int, std::vector<openrac_fn_entry>> tables;
    std::vector<std::string> cases;
};

Gate gate;

std::vector<uint8_t> bytes_of(const char* path) {
    std::vector<uint8_t> out;

    if (FILE* f = fopen(path, "rb")) {
        uint8_t block[65'536];

        while (const size_t n = fread(block, 1, sizeof block, f)) {
            out.insert(out.end(), block, block + n);
        }

        fclose(f);
    }

    return out;
}

/** The runtime asks for a level's program, to pair its code with the loaded one's. */
void level_program(int level) {
    const auto found = gate.programs.find(level);

    if (found == gate.programs.end()) {
        return;
    }

    const std::vector<uint8_t> data = bytes_of(found->second.c_str());
    uint32_t head[2];

    for (size_t at = 0; at + 8 <= data.size(); at += 8 + size_t{head[1]}) {
        memcpy(head, &data[at], 8);
        openrac_guest_add_level_program(level, head[0], &data[at + 8], head[1]);
    }
}

int this_level() {
    return LEVEL;
}

/** Puts a program's records of address, size and bytes in memory. */
bool place(const std::vector<uint8_t>& data) {
    uint32_t head[2];

    for (size_t at = 0; at + 8 <= data.size(); at += 8 + size_t{head[1]}) {
        memcpy(head, &data[at], 8);

        if (head[0] > kRam || head[1] > kRam - head[0] || head[1] > data.size() - at - 8) {
            return false;
        }

        memcpy(mem(head[0]), &data[at + 8], head[1]);
    }

    return !data.empty();
}

/** Reads the gate's description (discgate.py): a line for each thing, tabs between its fields. */
bool load(int argc, char** argv) {
    static std::vector<std::string> kinds;
    std::map<std::string, size_t> numbers;
    FILE* f = argc > 1 ? fopen(argv[1], "r") : nullptr;
    char line[4096];

    if (f == nullptr) {
        return false;
    }

    for (uint32_t i = 0; i < kRam; i += 4) {
        W32(i, i % 12 == 0 ? fbits(rndf(-100, 100)) : any_word());
    }

    struct Row {
        int overlay;
        uint32_t at;
        std::string name;
    };

    std::vector<Row> functions;
    std::vector<std::pair<Callee, std::string>> callees;

    while (fgets(line, sizeof line, f) != nullptr) {
        std::vector<std::string> field;
        line[strcspn(line, "\n")] = 0;

        for (char *rest = line, *one; (one = strsep(&rest, "\t")) != nullptr;) {
            field.emplace_back(one);
        }

        const std::string& what = field[0];
        const auto number = [&](size_t i) {
            return static_cast<uint32_t>(strtoul(field.at(i).c_str(), nullptr, 0));
        };

        if (what == "level") {
            LEVEL = atoi(field.at(1).c_str());
            GP = number(2);
        } else if (what == "relocate") {
            gate.low = number(1), gate.high = number(2);
            gate.text = number(3), gate.text_bytes = number(4);
        } else if (what == "memory") {
            if (!place(bytes_of(field.at(1).c_str()))) {
                return false;
            }
        } else if (what == "constants") {
            fixed.push_back({number(1), number(2)});
        } else if (what == "program") {
            gate.programs[atoi(field.at(1).c_str())] = field.at(2);
        } else if (what == "micro") {
            const std::vector<uint8_t> code(mem(number(2)), mem(number(2)) + number(3));
            vu0_code.assign(number(1), 0);
            vu0_code.insert(vu0_code.end(), code.begin(), code.end());
        } else if (what == "trials") {
            gate.trials = atoi(field.at(1).c_str());
            gate.seconds = atoi(field.at(2).c_str());
            gate.seed = number(3);
            extremes = number(4) != 0;
            ps2::fp::host_adder = number(5) != 0;
            filling = number(6) != 0;
            lanes_apart = number(7) != 0;
            above = number(8) != 0;
        } else if (what == "function") {
            functions.push_back({atoi(field.at(1).c_str()), number(2), field.at(3)});
            numbers.emplace(field.at(3), numbers.size() + 1);
        } else if (what == "callee") {
            callees.push_back({{number(1), nullptr, field.at(3)[0]}, field.at(2)});
        } else if (what == "case") {
            gate.cases.push_back(field.at(1));
        }
    }

    fclose(f);
    gate.names.reserve(numbers.size());
    std::map<std::string, const char*> kept;

    for (const auto& [name, _] : numbers) {
        gate.names.push_back(name);
        kept[name] = gate.names.back().c_str();
    }

    // No function of the table is ever called: what tells one from another is enough.
    for (const Row& r : functions) {
        gate.tables[r.overlay].push_back(
            {r.at, reinterpret_cast<openrac_host_fn>(numbers[r.name] << 4), kept[r.name]}
        );
    }

    for (const auto& [overlay, table] : gate.tables) {
        openrac_guest_register(overlay, table.data(), table.size());
    }

    kinds.reserve(callees.size());

    for (auto& [callee, text] : callees) {
        kinds.push_back(text);
        callee.kinds = kinds.back().c_str();
        CALLEES.push_back(callee);
    }

    openrac_guest_set_overlay_source(this_level);

    if (gate.high != 0) {
        // The boot program's code, which is not the one in memory with a level over it.
        const auto boot = bytes_of(gate.programs[-1].c_str());
        uint32_t head[2];

        for (size_t at = 0; at + 8 <= boot.size(); at += 8 + size_t{head[1]}) {
            memcpy(head, &boot[at], 8);

            if (gate.text >= head[0] && gate.text + gate.text_bytes <= head[0] + head[1]) {
                openrac_guest_set_relocation(
                    gate.low,
                    gate.high,
                    GP,
                    &boot[at + 8 + gate.text - head[0]],
                    gate.text,
                    gate.text_bytes
                );
            }
        }

        openrac_guest_set_level_range(gate.low, gate.high);
        openrac_guest_set_level_programs(level_program);

        if (LEVEL >= 0) {
            openrac_relocate_data(gate.low);  // pairs the programs' code, once for every case
        }
    }

    return true;
}

/** Loads a case; false when its object has a symbol nobody defines. */
bool load_case(const std::string& path) {
    void* const object = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    linked =
        object ? static_cast<const discdiff_case*>(dlsym(object, "discdiff_this_case")) : nullptr;

    if (linked == nullptr) {
        printf("%s: NOT LOADED: %s\n", path.c_str(), dlerror());
        return false;
    }

    for (uint32_t i = 0; i < linked->runs; ++i) {
        RUN.push_back({linked->run[i][0], linked->run[i][1]});
    }

    for (uint32_t i = 0; i < linked->callee_count; ++i) {
        const discdiff_callee& c = linked->callees[i];
        CALLEES.push_back({c.at, c.kinds, c.result});
    }

    CONSTANTS.assign(linked->constants, linked->constants + linked->constant_count);
    GLOBALS.assign(linked->globals, linked->globals + linked->global_count);
    back_words = RESULT == 'v' ? 0 : RESULT == 'o' ? 4 : RESULT == 'q' || RESULT == 'd' ? 2 : 1;
    again_ram.resize(kRam);
    return true;
}

/** Keeps what the disc's first run left, to tell what it leaves to chance. */
void keep_first(const ps2::Ee& ee, uint8_t* ram, const uint8_t* scratchpad) {
    again_written = watched[0].written;

    for (size_t b = 0; b < again_written.size(); ++b) {
        if (again_written[b]) {
            memcpy(&again_ram[b * Watched::kBlock], ram + b * Watched::kBlock, Watched::kBlock);
        }
    }

    again_scratchpad.assign(scratchpad, scratchpad + kScratchpadBytes);
    (void)ee;
}

/** The disc's result, by words. */
void result_words(const ps2::Ee& ee, uint32_t* out) {
    const ps2::Ee::Reg& v0 = ee.gpr[2];
    out[0] = RESULT == 'f' ? ee.fpr[0] : static_cast<uint32_t>(v0.lo);
    out[1] = static_cast<uint32_t>(v0.lo >> 32);
    out[2] = static_cast<uint32_t>(v0.hi);
    out[3] = static_cast<uint32_t>(v0.hi >> 32);
}

/** Calls the C, its arguments as words. */
uint64_t call_c(const uint32_t* args) {
    uint32_t given[64];
    size_t n = 0;

    for (; KINDS[n] != '\0' && n < std::size(given); ++n) {
        const bool address = args[n] - kArena < kArenaBytes && addresses.taken[n]
                             && strchr("wp", KINDS[n]) != nullptr;
        given[n] = above && address ? args[n] + kAbove : args[n];
    }

    memset(back_c, 0, sizeof back_c);
    linked->call(KINDS[n] == '\0' ? given : args, back_c);
    return back_c[0] | uint64_t{back_c[1]} << 32;
}

/** Puts the C's main memory at a second address too. Each case's process has pages of its own. */
bool see_above() {
    const int file = memfd_create("discgate", 0);

    if (file < 0 || ftruncate(file, kRam) != 0 || write(file, openrac_guest_base, kRam) != kRam) {
        return false;
    }

    for (const uint32_t at : {0u, kAbove}) {
        const int how = MAP_SHARED | MAP_FIXED;

        if (mmap(openrac_guest_base + at, kRam, PROT_READ | PROT_WRITE, how, file, 0)
            == MAP_FAILED) {
            return false;
        }
    }

    watched[1].again = openrac_guest_base + kAbove;
    return close(file) == 0;
}

/** The C starts with the VU0 registers the disc's code did. */
void give_vu0(
    const std::array<std::array<uint32_t, 4>, 32>& vf,
    const std::array<uint16_t, 16>& vi,
    const std::array<uint32_t, 4>& acc,
    uint32_t q
) {
    memcpy(openrac_vu0.vf, vf.data(), sizeof openrac_vu0.vf);
    memcpy(openrac_vu0.acc, acc.data(), sizeof openrac_vu0.acc);
    memcpy(&openrac_vu0.q, &q, 4);
    openrac_vu0.status = openrac_vu0.mac = openrac_vu0.clip = 0;

    for (size_t i = 0; i < vi.size(); ++i) {
        openrac_vu0.vi[i] = vi[i];
    }
}
#endif

/** What of a routine ran: the instructions, and the ranges that never did as text. */
struct Coverage {
    uint32_t ran = 0;
    std::string missed;
};

Coverage coverage(const Disc& disc, uint32_t at, uint32_t bytes) {
    const uint8_t* cover = &disc.cover[(at - run_start()) / 4];
    const uint32_t n = bytes / 4;
    Coverage out;

    for (uint32_t i = 0; i < n; ++i) {
        out.ran += cover[i];

        if (cover[i] == 0 && (i == 0 || cover[i - 1] != 0)) {
            uint32_t end = i;

            while (end + 1 < n && cover[end + 1] == 0) {
                ++end;
            }

            char text[40];
            snprintf(text, sizeof text, " +%X..+%X", i * 4, end * 4);
            out.missed += text;
        }
    }

    return out;
}

/** Says how much of the function ran, and what never did; so for each routine it runs with. */
void report(const Disc& disc, int same, int bad, int skipped) {
    const Coverage own = coverage(disc, ENTRY, SIZE);
    printf(
        "%s: %s, %d trials same, %d differ, %d skipped, %u/%u instructions run\n",
        NAME,
        bad    ? "DIFFERS"
        : same ? "SAME"
               : "NOTHING RUN",
        same,
        bad,
        skipped,
        own.ran,
        SIZE / 4
    );

    if (!own.missed.empty()) {
        printf("  never run:%s\n", own.missed.substr(0, 6000).c_str());
    }

#ifdef WIDE
    disc.edits.report();
#endif

    for (const auto& r : RUN) {
        const Coverage helper = coverage(disc, r[0], r[1]);

        if (&r < &RUN[OWN] && r[0] != ENTRY && helper.ran != 0 && !helper.missed.empty()) {
            printf("  in %08X, never run:%s\n", r[0], helper.missed.substr(0, 6000).c_str());
        }
    }
}

// discdiff.py --search: which of GROUPS' numbers are in the C now (OPENRAC_LITERAL).
void put(const std::vector<bool>& chosen) {
    memset(openrac_literal_is, 0, sizeof openrac_literal_is);

    for (size_t g = 0; g < GROUPS.size(); ++g) {
        for (const auto& [k, value] : GROUPS[g]) {
            if (chosen[g]) {
                openrac_literal_is[k] = 1;
                openrac_literal[k] = value;
            }
        }
    }
}

}  // namespace

extern "C" {

/** Every stub of a function the C calls comes here (discdiff.py writes them). */
uint64_t discdiff_call(uint32_t at, char kind, int n, const uint32_t* args) {
    if (calls[side].size() > 200'000) {
        siglongjmp(escape, SIGALRM);
    }

    if (TAKES_NOTHING(at)) {
        n = 0;
    }

    const uint32_t v = result_of(at, calls[side].size(), kind);
    std::vector<uint32_t> given(args, args + n);
    WRITES(at, calls[side].size(), given, openrac_guest_base);
    note(calls[side], at, std::vector<uint32_t>(given), openrac_guest_base);
    fill_locals(at, calls[side].size(), given, openrac_guest_base);
    return v;
}
}

namespace {
/** discdiff_call to an address that is no function's: `kinds` is Call::open, `registers` as the disc's. */
uint32_t open_call(uint32_t at, std::string kinds, std::vector<uint32_t> registers) {
    for (size_t k = 0; k < kinds.size(); ++k) {
        kinds[k] = NOT_SET(at, k) ? ' ' : kinds[k];
    }

    if (TAKES_NOTHING(at)) {
        return static_cast<uint32_t>(discdiff_call(at, 'w', 0, nullptr));
    }

    if (calls[side].size() > 200'000) {
        siglongjmp(escape, SIGALRM);
    }

    const uint32_t v = result_of(at, calls[side].size(), 'w');
    WRITES(at, calls[side].size(), std::vector<uint32_t>(), openrac_guest_base);
    note(calls[side], at, std::move(registers), openrac_guest_base, kinds);
    fill_locals(at, calls[side].size(), std::vector<uint32_t>(), openrac_guest_base);
    return v;
}

/** open_call from the arguments of openrac_guest_call_regs. */
uint32_t open_call(uint32_t at, const char* text, const uint64_t* general, const float* single) {
    std::vector<uint32_t> registers(kOpen);

    for (int i = 0; i < 8; ++i) {
        registers[i] = static_cast<uint32_t>(general[i]);
        registers[8 + i] = static_cast<uint32_t>(general[i] >> 32);
        registers[16 + i] = fbits(single[i]);
    }

    return open_call(at, registers_of(text), std::move(registers));
}

// A pointer's arguments can be calls through others: each gets an entry of its own, and they take turns.
constexpr uint32_t kPointers = 256;
uint32_t pointers_called[kPointers], pointers_made;
const char* pointer_types[kPointers];  // the types the C calls them with

void* through_pointer(const char* type, uint32_t a);
}  // namespace

extern "C" {

#ifdef DISCDIFF_LINKED
/** The stubs of discgate.py's cases, their arguments by words. */
void discdiff_call_words(uint32_t at, char kind, int n, const uint32_t* args, uint32_t* back) {
    discdiff_words(kind, static_cast<uint32_t>(discdiff_call(at, kind, n, args)), back);
}
#endif

/** The port's own data as the C is to see it. */
static uint32_t in_reach(uint32_t a) {
#ifdef DISCDIFF_LINKED
    return above ? a + kAbove : a;
#else
    return a;
#endif
}

uint32_t openrac_guest_frame(uint32_t size) {
    openrac_guest_sp = (openrac_guest_sp - size) & ~15u;
    return openrac_guest_sp;
}

uint32_t openrac_guest_static_site(uint32_t, uint64_t, int* fresh) {
    *fresh = 0;
    return in_reach(kStatics);
}

#ifdef DISCDIFF_LINKED
void openrac_guest_reach_first(openrac_reach_site*) {}
#endif

#ifndef DISCDIFF_LINKED
uint64_t openrac_guest_cache_generation(void) {
    return 0;
}
#endif

#ifndef DISCDIFF_LINKED
void openrac_ee_dma_register(const char*, uint32_t, uint32_t) {}
#endif

/** A text of the C: where the function's own code keeps it (rac3-decomp's DNAS_STRING), or the program's data. */
uint32_t openrac_guest_string(const char* text, size_t size) {
    static std::map<const char*, uint32_t> found;

    if (const auto known = found.find(text); known != found.end()) {
        return in_reach(known->second);
    }

    for (uint32_t at = ENTRY; at + size <= ENTRY + SIZE; at += 4) {
        if (memcmp(mem(at), text, size) == 0) {
            return in_reach(found[text] = at);
        }
    }

    for (uint32_t at = 0x00100000u; at + size <= kStackLow; at += 8) {
        if (memcmp(mem(at), text, size) == 0) {
            return in_reach(found[text] = at);
        }
    }

    printf("%s: the disc has no text \"%s\"\n", NAME, text);
    exit(1);
}

#ifndef DISCDIFF_LINKED
/** A call through a pointer to a function the case does not know: only where it goes is compared. */
const Callee* callee_at(uint32_t) {
    return nullptr;  // discdiff_function gives a function the case knows its stub
}

void* discdiff_function(const char* type, uint32_t a) {
    for (const At& p : POINTERS) {
        if (p.at == a) {
            return reinterpret_cast<void*>(p.function);
        }
    }

    return through_pointer(type, a);
}

void* openrac_guest_function(uint32_t a) {
    return discdiff_function("", a);
}

uint64_t discdiff_call_regs(
    const char* text, uint32_t a, const uint64_t* general, const float* single, float* r, int
) {
    std::vector<uint32_t> args;
    char kind = 'w';
    bool known = false;
#ifdef DISCDIFF_LINKED
    a = below(a);
#endif

    for (const Callee& c : CALLEES) {
        if (c.at != a) {
            continue;
        }

        known = true;
        kind = c.result;
        int integers = 0, floats = 0;

        for (const char* k = c.kinds; *k != '\0' && integers < 8 && floats < 8; ++k) {
            if (*k == 'o') {  // a vector: its four words as one, as a stub has them (discdiff.py)
                const uint64_t low = general[integers];
                const uint64_t high =
                    openrac_guest_hi_pending && integers < 4 ? openrac_guest_hi_args[integers] : 0;
                args.push_back(static_cast<uint32_t>(low ^ low >> 32 ^ high ^ high >> 32));
                ++integers;
                continue;
            }

            args.push_back(
                *k == 'f' ? fbits(single[floats++]) : static_cast<uint32_t>(general[integers++])
            );
        }

        break;
    }

    openrac_guest_hi_pending = 0;
    const uint64_t v = known ? discdiff_call(a, kind, static_cast<int>(args.size()), args.data())
                             : open_call(a, text, general, single);

    if (kind == 'o') {  // as Disc::call gives one
        const uint32_t t = static_cast<uint32_t>(v);
        openrac_guest_hi_result = (t ^ 0x80000000u) | static_cast<uint64_t>(t) << 32;
        return t | static_cast<uint64_t>(t ^ 0x00400000u) << 32;
    }

    if (r != nullptr) {
        const uint32_t bits = kind == 'f' || !known ? static_cast<uint32_t>(v) : 0;
        memcpy(r, &bits, 4);
    }

    return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(v)));
}

uint64_t openrac_guest_call_regs(
    uint32_t a, const uint64_t* general, const float* single, float* r, int float_result
) {
    return discdiff_call_regs("", a, general, single, r, float_result);
}
#else
namespace {
const Callee* callee_at(uint32_t a) {
    // A case's own come last.
    for (size_t i = CALLEES.size(); i-- != 0;) {
        if (CALLEES[i].at == a) {
            return &CALLEES[i];
        }
    }

    return nullptr;
}

/** Whether an argument word is the last of a vector's four, by what the function at the address takes. */
bool ends_a_vector(uint32_t at, size_t word) {
    const Callee* const c = callee_at(at);
    size_t first = 0;

    for (const char* k = c != nullptr ? c->kinds : ""; *k != '\0' && first <= word; ++k) {
        first += *k == 'o'                             ? 4
                 : *k == 'q' || *k == 'd'              ? 2
                 : *k == 'x' || *k == 'y' || *k == 'z' ? 0
                                                       : 1;

        if (*k == 'o' && first == word + 1) {
            return true;
        }
    }

    return false;
}

bool argument_differs(const Call& a, const Call& b, size_t i) {
    if (difference(a.args[i], b.args[i]) == kWrong && ends_a_vector(a.at, i)
        && three_agree(
            reinterpret_cast<const uint8_t*>(&a.args[i - 3]),
            reinterpret_cast<const uint8_t*>(&b.args[i - 3])
        )) {
        worst = std::max(worst, kLane);
        seen |= 1u << kLane;
        return true;
    }

    return differ(a.args[i], b.args[i]);
}
}  // namespace
#endif

/** A call through a pointer: its arguments are what the callee's declaration has, taken from the
 *  registers the C left them in, as the disc's are; for a function nobody knows, what the type it is
 *  called with has. Both kinds of result register then have the same. */

/** What discdiff_through_pointer keeps: the six integer registers, eight float ones, the results, the entry. */
struct Registers {
    uint64_t general[6];
    double single[8];
    uint64_t low, high;
    double real;
    uint64_t entry;
};

void discdiff_from_registers(Registers* at, const uint64_t* stack) {
    const uint32_t called = pointers_called[at->entry % kPointers];
    const char* const type = pointer_types[at->entry % kPointers];
    const Callee* const c = callee_at(called);
    std::vector<uint32_t> args;
    int integers = 0, floats = 0;
    const auto next = [&] {
        const uint64_t v = integers < 6 ? at->general[integers] : *stack++;
        ++integers;
        return v;
    };

    const std::string own = c == nullptr ? kinds_of(type) : c->kinds;
    std::string open(16, ' ');
    std::vector<uint32_t> registers(kOpen);
    size_t general = 0, single = 8;  // the disc's

    for (const char* k = own.c_str(); *k != '\0'; ++k) {
        uint64_t v[2] = {};

        if (*k == 'x' || *k == 'z') {
            next();

            if (*k == 'z') {
                next();
            }

            continue;
        }

        if (*k == 'y') {
            stack += floats++ >= 8;
            continue;
        }

        if (*k == 'f' || *k == 'd') {
            memcpy(v, floats < 8 ? static_cast<const void*>(&at->single[floats]) : stack++, 8);
            ++floats;
        } else if (*k == 'o') {
            integers = integers == 5 ? 6 : integers;  // both halves or none are in registers
            v[0] = next();
            v[1] = next();
        } else {
            v[0] = next();
        }

        uint32_t words[4];
        memcpy(words, v, 16);

        if (c == nullptr) {
            size_t& at_register = *k == 'f' ? single : general;

            if (at_register < (*k == 'f' ? 16 : 8)) {
                open[at_register] = *k;
                registers[*k == 'f' ? at_register + 8 : at_register] = words[0];

                if (*k != 'f') {
                    registers[at_register + 8] = words[1];
                }
            }

            ++at_register;
            continue;
        }

#ifdef DISCDIFF_LINKED
        if (strchr("BbHh", *k) != nullptr) {
            discdiff_words(*k, words[0], words);
        }

        args.insert(args.end(), words, words + (*k == 'o' ? 4 : *k == 'q' || *k == 'd' ? 2 : 1));
#endif
    }

    uint32_t back[4] = {};

    if (c == nullptr) {
        back[0] = open_call(called, open, std::move(registers));
    }
#ifdef DISCDIFF_LINKED
    else {
        discdiff_call_words(called, c->result, static_cast<int>(args.size()), args.data(), back);
    }
#endif

    const bool whole = c != nullptr && strchr("qdo", c->result) != nullptr;
    at->low = whole ? back[0] | uint64_t{back[1]} << 32
                    : static_cast<uint64_t>(int64_t{static_cast<int32_t>(back[0])});
    at->high = back[2] | uint64_t{back[3]} << 32;
    memcpy(&at->real, back, 8);
}

#if defined(__x86_64__)
void discdiff_pointers(void);
__asm__(".globl discdiff_through_pointer\n"
        "discdiff_through_pointer:\n"
        "  pushq %rbp\n  movq %rsp, %rbp\n  subq $144, %rsp\n"
        "  movq %rdi, 0(%rsp)\n  movq %rsi, 8(%rsp)\n  movq %rdx, 16(%rsp)\n"
        "  movq %rcx, 24(%rsp)\n  movq %r8, 32(%rsp)\n  movq %r9, 40(%rsp)\n"
        "  movsd %xmm0, 48(%rsp)\n  movsd %xmm1, 56(%rsp)\n  movsd %xmm2, 64(%rsp)\n"
        "  movsd %xmm3, 72(%rsp)\n  movsd %xmm4, 80(%rsp)\n  movsd %xmm5, 88(%rsp)\n"
        "  movsd %xmm6, 96(%rsp)\n  movsd %xmm7, 104(%rsp)\n  movq %r11, 136(%rsp)\n"
        "  movq %rsp, %rdi\n  leaq 16(%rbp), %rsi\n  call discdiff_from_registers\n"
        "  movq 112(%rsp), %rax\n  movq 120(%rsp), %rdx\n  movsd 128(%rsp), %xmm0\n"
        "  leave\n  ret\n"
        ".balign 16\n.globl discdiff_pointers\n"
        "discdiff_pointers:\n"
        ".set entry, 0\n"
        ".rept 256\n"
        "  .balign 16\n  movl $entry, %r11d\n  jmp discdiff_through_pointer\n"
        "  .set entry, entry + 1\n"
        ".endr\n");
#else
#error                                                                                             \
    "discdiff.py and discgate.py run on x86-64: a call through a pointer reads its arguments from the registers"
#endif

namespace {
/** What the C calls through a pointer to a function the case has no stub of. */
void* through_pointer(const char* type, uint32_t a) {
    const uint32_t entry = pointers_made++ % kPointers;
#ifdef DISCDIFF_LINKED
    a = below(a);
#endif
    pointers_called[entry] = a;
    pointer_types[entry] = type;
    return reinterpret_cast<char*>(discdiff_pointers) + 16 * entry;
}
}  // namespace

#ifdef DISCDIFF_LINKED
openrac_host_fn discdiff_function(const char* type, gaddr a) {
    return reinterpret_cast<openrac_host_fn>(through_pointer(type, a));
}

openrac_host_fn openrac_guest_function(gaddr a) {
    return discdiff_function("", a);
}

uint64_t discdiff_call_regs(
    const char* text, gaddr a, const uint64_t* general, const float* single, float* r, int
) {
    std::vector<uint32_t> args;
    const Callee* const c = callee_at(a);
    const char kind = c != nullptr ? c->result : 'w';
    int integers = 0, floats = 0, count = 0;

    for (const char* k = c != nullptr ? c->kinds : ""; *k != '\0'; ++k) {
        if ((*k == 'f' || *k == 'y' ? floats : integers) == 8) {
            break;  // on the stack
        }

        if (*k == 'f' || *k == 'y') {
            if (*k == 'f') {
                args.push_back(fbits(single[floats]));
            }

            ++floats;
            continue;
        }

        if (*k == 'x' || *k == 'z') {
            ++integers;
            continue;
        }

        const uint64_t low = general[integers];
        const uint64_t high =
            openrac_guest_hi_pending && integers < 4 ? openrac_guest_hi_args[integers] : 0;
        const uint32_t words[] =
            {static_cast<uint32_t>(low),
             static_cast<uint32_t>(low >> 32),
             static_cast<uint32_t>(high),
             static_cast<uint32_t>(high >> 32)};
        count = *k == 'o' ? 4 : *k == 'q' || *k == 'd' ? 2 : 1;
        const size_t first = args.size();
        args.insert(args.end(), words, words + count);

        if (count == 1) {
            discdiff_words(*k, words[0], &args[first]);
        }

        ++integers;
    }

    openrac_guest_hi_pending = 0;
    uint32_t back[4] = {};

    if (c == nullptr) {
        back[0] = open_call(a, text, general, single);
    } else {
        discdiff_call_words(a, kind, static_cast<int>(args.size()), args.data(), back);
    }

    if (r != nullptr) {
        memcpy(r, kind == 'f' || c == nullptr ? &back[0] : &back[1], 4);
    }

    openrac_guest_hi_result = kind == 'o' ? back[2] | uint64_t{back[3]} << 32 : 0;

    return kind == 'q' || kind == 'd' || kind == 'o'
               ? back[0] | uint64_t{back[1]} << 32
               : static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(back[0])));
}

uint64_t openrac_guest_call_regs(
    gaddr a, const uint64_t* general, const float* single, float* r, int float_result
) {
    return discdiff_call_regs("", a, general, single, r, float_result);
}
#endif

#ifndef DISCDIFF_LINKED
// The copy that runs is the one the C was written from.
uint32_t openrac_code_in_copy(int, uint32_t, uint32_t, uint32_t, uint32_t target) {
    return target;
}

uint32_t openrac_call_in_copy(int, uint32_t, uint32_t, uint32_t, uint32_t target) {
    return target;
}

uint32_t openrac_data_in_copy(int, uint32_t, uint32_t, uint32_t, uint32_t target) {
    return target;
}

uint32_t openrac_code_formed(int, uint32_t, uint32_t, uint32_t, uint32_t target, uint32_t) {
    return target;
}

uint32_t openrac_link(const uint32_t* targets, int count) {
    for (int i = 0; i < count; ++i) {
        if (static_cast<int>(targets[i] >> 24) - 1 == LEVEL) {
            return targets[i] & 0xFFFFFF;
        }
    }

    return targets[0] & 0xFFFFFF;
}

uint32_t openrac_link_copy(
    const uint32_t* copies, const uint32_t* targets, int count, uint32_t self
) {
    int found = 0;

    for (int i = count - 1; i >= 0; --i) {
        if (static_cast<int>(copies[i] >> 24) - 1 == LEVEL) {
            found = i;

            if ((copies[i] & 0xFFFFFF) == self) {
                break;
            }
        }
    }

    return targets[found];
}

// As the runtime does, from the disc's code: the k-th call the caller makes to one of the places.
uint32_t openrac_folded_call(
    const uint32_t* places, int count, uint32_t caller, uint32_t size, int k
) {
    uint32_t last = count > 0 ? places[0] & 0xFFFFFF : 0;

    for (uint32_t p = caller; p < caller + size; p += 4) {
        const uint32_t word = R32(p);
        const uint32_t target = (word & 0x03FFFFFF) << 2;

        for (int i = 0; word >> 26 == 3 && i < count; ++i) {
            const int level = static_cast<int>(places[i] >> 24) - 1;

            // Another level's place can have the address of another function of this one.
            if ((places[i] & 0xFFFFFF) == target && (level == LEVEL || level == -1)) {
                last = target;

                if (k-- == 0) {
                    return target;
                }

                break;
            }
        }
    }

    return last;
}

uint32_t openrac_level_call(uint32_t, uint32_t, uint32_t callee) {
    return callee;
}

uint32_t openrac_relocate_code(uint32_t a) {
    return a;
}

// Where another level's address is in the one that is loaded (discdiff.py Disc.moved_from).
uint32_t openrac_relocate_level_data(uint32_t level, uint32_t a) {
    for (const Moved& m : MOVED) {
        if (m.level == static_cast<int>(level) && m.from == a) {
            return m.to;
        }
    }

    return a;
}

uint32_t openrac_relocate_level_code(uint32_t level, uint32_t a) {
    return openrac_relocate_level_data(level, a);
}

void openrac_guest_reach_first(void*) {}

uint32_t openrac_relocate_data(uint32_t a) {
    return a;
}
#endif
}

namespace {

/** The memories a trial starts from, to run the C on again. */
struct Start {
    const uint8_t* ram = nullptr;
    std::vector<uint8_t> scratchpad, hardware, vu;

    void keep(const std::vector<uint8_t>& before) {
        ram = before.data();
        scratchpad.assign(mem(kScratchpad), mem(kScratchpad) + kScratchpadBytes);
        hardware.assign(mem(kHardware), mem(kHardware) + kHardwareBytes);
        vu.assign(mem(kVu0Memory), mem(kVu0Memory) + kVu0Bytes);
    }

    void restore() const {
        copy_written(openrac_guest_base, ram, false, true);
        memcpy(mem(kScratchpad), scratchpad.data(), kScratchpadBytes);
        memcpy(mem(kHardware), hardware.data(), kHardwareBytes);
        memcpy(mem(kVu0Memory), vu.data(), kVu0Bytes);
    }
};

/** Looks for the numbers with which the C does what the disc's code does: trial by trial, the
 *  groups that would bring it nearer are counted, and one that only ever does is taken. */
struct Search {
    std::vector<bool> now = std::vector<bool>(GROUPS.size());
    std::vector<int> nearer = std::vector<int>(GROUPS.size()), farther = nearer;
    std::vector<bool> told = now;  // changing it back shows
    Start start;
    int clean = 0, changes = 0;

    /** How far the C is from the disc with some numbers: 0 the same, less the later they part. */
    static uint64_t distance(
        Disc& disc, const Start& start, const uint32_t* args, const std::vector<bool>& chosen
    ) {
        start.restore();
        put(chosen);
        calls[1].clear();
        side = 1;
        senseless = true;  // quiet
        openrac_guest_sp = in_reach(kStack);
        static uint64_t result;

        if (sigsetjmp(escape, 1) != 0) {
            guard(0);
            return 2'000'000'000;
        }

        guard(2);
        fenv_t mode;
        fegetenv(&mode);
        openrac_ee_float_mode(0, 0);
        result = call_c(args);
        fesetenv(&mode);
        guard(0);
        size_t i = 0;

        while (i < calls[0].size() && i < calls[1].size()) {
            std::vector<bool> undefined;

            for (size_t k = 0; k < calls[0][i].args.size(); ++k) {
                undefined.push_back(calls[0][i].args[k] != again[i].args[k]);
            }

            if (!same_call(calls[0][i], calls[1][i], undefined)) {
                break;
            }

            ++i;
        }

        const bool all = i == calls[0].size() && i == calls[1].size();
        return (all ? 0 : 1'000'000'000 - std::min<uint64_t>(i, 100'000) * 1000)
               + std::min(compare(disc, result), 900);
    }

    void trial(Disc& disc, const uint32_t* args) {
        const uint64_t base = distance(disc, start, args, now);
        clean = base == 0 ? clean + 1 : 0;

        for (size_t g = 0; g < GROUPS.size(); ++g) {
            if (base == 0 && told[g]) {
                continue;
            }

            std::vector<bool> other = now;
            other[g] = !other[g];

            for (size_t h = 0; other[g] && h < GROUPS.size(); ++h) {  // one number for a literal
                if (h != g && other[h]) {
                    for (const auto& [k, v] : GROUPS[g]) {
                        for (const auto& [l, w] : GROUPS[h]) {
                            other[h] = other[h] && k != l;
                        }
                    }
                }
            }

            const uint64_t d = distance(disc, start, args, other);
            nearer[g] += d < base;
            farther[g] += d > base;
            told[g] = told[g] || (base == 0 && d > 0);
        }

        size_t best = GROUPS.size();

        for (size_t g = 0; g < GROUPS.size(); ++g) {
            const bool good = nearer[g] >= 3 && nearer[g] > 4 * farther[g];

            if (good
                && (best == GROUPS.size()
                    || nearer[g] - farther[g] > nearer[best] - farther[best])) {
                best = g;
            }
        }

        if (best < GROUPS.size() && changes++ < 200) {
            for (size_t h = 0; !now[best] && h < GROUPS.size(); ++h) {
                for (const auto& [k, v] : GROUPS[best]) {
                    for (const auto& [l, w] : GROUPS[h]) {
                        now[h] = now[h] && k != l;
                    }
                }
            }

            now[best] = !now[best];
            clean = 0;
            std::fill(nearer.begin(), nearer.end(), 0);
            std::fill(farther.begin(), farther.end(), 0);
            std::fill(told.begin(), told.end(), false);
        }
    }

    void report(const Disc& disc) const {
        const auto list = [&](const char* what, auto wanted) {
            printf("  %s:", what);

            for (size_t g = 0; g < GROUPS.size(); ++g) {
                if (wanted(g)) {
                    for (const auto& [k, v] : GROUPS[g]) {
                        printf(" #%d>%.9g", k, v);
                    }

                    printf(";");
                }
            }

            printf("\n");
        };
        printf("%s: search: %d trials the same in a row, %d changes\n", NAME, clean, changes);
        list("taken", [&](size_t g) { return now[g]; });
        list("taken but not told", [&](size_t g) { return now[g] && !told[g]; });
        list("left and told", [&](size_t g) { return !now[g] && told[g]; });
        list("not told", [&](size_t g) { return !now[g] && !told[g]; });
        printf("  patched words never run:");

        for (const uint32_t at : PATCHED) {
            if (disc.cover[(ENTRY - run_start() + at) / 4] == 0) {
                printf(" +%X", at);
            }
        }

        printf("\n");
    }
};

}  // namespace

int main(int argc, char** argv) {
    constexpr int shown = 3;  // the trials that differ to print before giving up
#ifdef DISCDIFF_LINKED
    const uint64_t random_seed = 1;
#else
    const int trials = atoi(argv[1]);
    const uint64_t random_seed = strtoull(argv[2], nullptr, 0);
#endif
    rng ^= random_seed * 0x2545F4914F6CDD1Dull;
    void* space = mmap(
        nullptr,
        0x100000000ull,
        PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE,
        -1,
        0
    );

    if (space == MAP_FAILED) {
        return 2;
    }

    openrac_guest_base = static_cast<uint8_t*>(space);
    fesetround(FE_TOWARDZERO);  // the interpreter's VU counts on the host's mode

    if (!load(argc, argv)) {
        return 2;
    }

#ifdef DISCDIFF_LINKED
    // Each case has a process of its own, with the level in memory and its code paired.
    const auto next_case = [] {
        for (const std::string& path : gate.cases) {
            fflush(nullptr);
            const pid_t child = fork();

            if (child == 0) {
                if (!load_case(path) || (above && !see_above())) {
                    fflush(nullptr);
                    _exit(3);
                }

                return true;
            }

            int status = 0;
            waitpid(child, &status, 0);

            if (WIFSIGNALED(status)) {
                printf("%s: THE TEST STOPPED, signal %d\n", path.c_str(), WTERMSIG(status));
            }

            printf("@done\t%s\n", path.c_str());
        }

        return false;
    };

    if (!next_case()) {
        return 0;
    }

    alarm(0);
    const int trials = gate.trials;
    rng ^= gate.seed * 0x9E3779B97F4A7C15ull;
#endif

#ifdef WIDE
    rooms.begin();
#endif

    struct sigaction action{};
    action.sa_sigaction = on_signal;
    action.sa_flags = SA_NODEFER | SA_SIGINFO;

    for (const int s : {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGALRM, SIGABRT}) {
        sigaction(s, &action, nullptr);
    }

    static Disc disc;
    static std::vector<uint8_t> before(openrac_guest_base, openrac_guest_base + kRam);
#ifdef DISCDIFF_LINKED
    at_start = before.data();
    std::vector<uint8_t> judged(disc.cover.size()), of_trial;
#endif
    memcpy(disc.memory.ram(0), before.data(), kRam);
    watched[0].ram = disc.memory.ram(0);
    watched[1].ram = openrac_guest_base;

    for (Watched& w : watched) {
        w.written.fill(true);
        w.watch();
    }

    static int same = 0, bad = 0, skipped = 0;
    static Search search;

    const time_t began = time(nullptr);
    const time_t enough = !GROUPS.empty() || trials > 10000 ? 600 : GUIDED ? 90 : 40;
    guide.begin(before, random_seed);
#ifdef DISCDIFF_LINKED
    int kinds_of[kWrong + 1] = {};
    int left[3] = {};
    uint32_t first_v0 = 0, first_f0 = 0;
    size_t last_reached = 0;
    int since = 0;
#endif

    for (int t = 0; t < trials && bad < shown; ++t) {
        if (DECOMPILED && time(nullptr) - began > enough) {
            break;  // most of its data makes it loop: what ran says enough
        }

#ifdef DISCDIFF_LINKED
        since = disc.reached() > last_reached ? 0 : since + 1;
        last_reached = disc.reached();

        if (time(nullptr) - began > gate.seconds
            || (same >= 60 && (disc.reached() == disc.whole() ? since >= 40 : since >= 300))) {
            break;
        }
#else
        if (GUIDED && same >= 300 && disc.reached() == disc.whole()) {
            break;
        }
#endif

        if (GUIDED) {
            guide.start();
        }

        uint32_t args[64] = {};
        trial_seed = next64() | 1;
        fill(disc);

        for (size_t i = 0; i < strlen(KINDS); ++i) {
            const char kind = i < strlen(ARGS) ? ARGS[i] : '?';
            args[i] = pick(kind == '?' && (KINDS[i] == 'f' || KINDS[i] == 'd') ? 'f' : kind);
        }

#ifdef SEED
        SEED(args);
#endif

        if (GUIDED) {
            guide.apply(args);
        }

        // A caller hands a char or short on as the register holds it: extended.
        for (size_t i = 0; i < strlen(NARROW); ++i) {
            args[i] = NARROW[i] == 'B'   ? static_cast<uint8_t>(args[i])
                      : NARROW[i] == 'b' ? static_cast<uint32_t>(static_cast<int8_t>(args[i]))
                      : NARROW[i] == 'H' ? static_cast<uint16_t>(args[i])
                      : NARROW[i] == 'h' ? static_cast<uint32_t>(static_cast<int16_t>(args[i]))
                                         : args[i];
        }

#if defined(VU0_BEFORE) && !defined(VU0_RANDOM)
        VU0_BEFORE(disc.vu0.vf);
#endif
        for (size_t b = 0; b < guide.dirty.size(); ++b) {
            guide.dirty[b] |= watched[1].written[b];
        }

        copy_written(before.data(), openrac_guest_base, false, true);
        copy_written(disc.memory.ram(0), before.data(), true, true);
        watched[0].watch();
        watched[1].watch();
        memcpy(disc.memory.scratchpad(0), mem(kScratchpad), kScratchpadBytes);
        memcpy(disc.hardware.data(), mem(kHardware), kHardwareBytes);
        memcpy(disc.vu_data.data(), mem(kVu0Memory), kVu0Bytes);
        calls[0].clear();
        calls[1].clear();
        side = 0;
        disc.junk = trial_seed * 0x9E3779B97F4A7C15ull | 1;
        disc.wild = false;
        disc.ee.mirrored = disc.ee.rounded = 0;
        const auto vu0_before = disc.vu0.vf;
        const auto vi_before = disc.vu0.vi;
        const auto acc_before = disc.vu0.acc;
        const uint32_t q_before = disc.vu0.q;
        // The disc's side as it was before its run.
        const auto rewind = [&] {
            if (disc.ee.mirrored != 0) {
                watched[0].all();
            }

            copy_written(disc.memory.ram(0), before.data(), true, false);
            watched[0].watch();
            memcpy(disc.memory.scratchpad(0), mem(kScratchpad), kScratchpadBytes);
            memcpy(disc.hardware.data(), mem(kHardware), kHardwareBytes);
            memcpy(disc.vu_data.data(), mem(kVu0Memory), kVu0Bytes);
            disc.vu0.vf = vu0_before;
            disc.vu0.vi = vi_before;
            disc.vu0.acc = acc_before;
            disc.vu0.q = q_before;
            disc.vu0.clip = disc.vu0.mac = disc.vu0.status = 0;
        };
        bool ran = disc.run(args);

        while (GUIDED && guide.mend(ran)) {
            rewind();
            calls[0].clear();
            disc.junk = trial_seed * 0x9E3779B97F4A7C15ull | 1;
            disc.wild = false;
            disc.ee.mirrored = disc.ee.rounded = 0;
            guide.change_last(args, {openrac_guest_base, before.data(), disc.memory.ram(0)});
            ran = disc.run(args);
        }

        if (GUIDED && ran) {
            guide.learn(disc.reached(), calls[0].size());
        }

        if (ran && !DECOMPILED) {
            again = calls[0];
            result_again = RESULT == 'f' ? disc.ee.fpr[0]
                           : RESULT == 'q' || RESULT == 'd'
                               ? disc.ee.gpr[2].lo
                               : static_cast<uint32_t>(disc.ee.gpr[2].lo);
        } else if (ran) {
            again = std::move(calls[0]);
            calls[0].clear();
#ifdef DISCDIFF_LINKED
            keep_first(disc.ee, disc.memory.ram(0), disc.memory.scratchpad(0));
            result_words(disc.ee, back_again);
            first_v0 = static_cast<uint32_t>(disc.ee.gpr[2].lo);
            first_f0 = disc.ee.fpr[0];
#endif
            result_again = RESULT == 'f' ? disc.ee.fpr[0]
                           : RESULT == 'q' || RESULT == 'd'
                               ? disc.ee.gpr[2].lo
                               : static_cast<uint32_t>(disc.ee.gpr[2].lo);
            rewind();
#ifdef DISCDIFF_LINKED
            // Lanes the code never sets, and locals: other junk than in the first run, so what comes of them differs
            // between the disc's own runs and is not held against the C.
            for (size_t r = 1; lanes_apart && r < disc.vu0.vf.size(); ++r) {
                for (int lane = 0; lane < 4; ++lane) {
                    disc.vu0.vf[r][lane] = fbits(1.5f + static_cast<float>(4 * r + lane));
                }
            }
#endif
#ifdef DISCDIFF_LINKED
            const std::vector<uint8_t> so_far = disc.cover;
            std::fill(disc.cover.begin(), disc.cover.end(), 0);
#endif
            ran = disc.run(args) && again.size() == calls[0].size();
#ifdef DISCDIFF_LINKED
            of_trial = disc.cover;

            for (size_t i = 0; i < so_far.size(); ++i) {
                disc.cover[i] |= so_far[i];
            }
#endif

            for (size_t i = 0; ran && i < again.size(); ++i) {
                ran = again[i].at == calls[0][i].at;
            }
        }

        if (disc.ee.mirrored != 0) {
            watched[0].all();
        }

        if (!ran) {
            skipped++;
            copy_written(openrac_guest_base, before.data(), false, true);
            watched[1].watch();
            continue;
        }

#ifdef AFTER_DISC
        AFTER_DISC(disc.memory.ram(0), disc.vu0.vf);
#endif
        if (!GROUPS.empty()) {
            if (!disc.wild && disc.ee.mirrored == 0) {
                search.start.keep(before);
                search.trial(disc, args);
            }

            copy_written(openrac_guest_base, before.data(), false, true);

            if (search.clean >= 400) {
                break;
            }

            continue;
        }

#ifdef DISCDIFF_LINKED
        result_words(disc.ee, back_disc);
        // Of a function whose C is void: does the disc's leave something in the result's registers?
        left[0] += static_cast<uint32_t>(disc.ee.gpr[2].lo) == first_v0;
        left[1] += disc.ee.fpr[0] == first_f0;
        left[2]++;
        give_vu0(vu0_before, vi_before, acc_before, q_before);
        seen = 0;
        openrac_guest_last_entry = ENTRY;
        openrac_guest_last_fn = reinterpret_cast<openrac_host_fn>(linked->function);
        openrac_guest_hi_pending = 0;
#endif
        side = 1;
        // A vector at an address that is none of a quadword's: the console rounds it down, C's structures do not, and
        // the game has no such pointer. (Only for the gate: the hand-written checks choose their pointers.)
#ifdef DISCDIFF_LINKED
        const bool between = disc.ee.rounded != 0;
#else
        const bool between = false;
#endif
        senseless = DECOMPILED && (disc.wild || disc.ee.mirrored != 0 || between);
        openrac_guest_sp = in_reach(kStack);
        static uint64_t result;
        const int stopped = sigsetjmp(escape, 1);

        if (stopped == 0) {
            guard(DECOMPILED ? 2 : 20);
            // As on the game's thread: toward zero, no denormals. The interpreter has a mode of its own.
            fenv_t mode;
            fegetenv(&mode);
            openrac_ee_float_mode(0, 0);
            openrac_no_result = 0;
#ifdef WIDE
            rooms.start();
#endif
            result = call_c(args);
            fesetenv(&mode);
        }

        guard(0);

        if (stopped != 0) {
            say("  the C stopped with signal %d\n", stopped);
        }

        const bool apart = compare(disc, result) != 0 || stopped != 0;
#ifdef DISCDIFF_LINKED
        // What a trial ran counts as checked only when its comparison does.
        for (size_t i = 0; (!apart || !senseless) && i < of_trial.size(); ++i) {
            judged[i] |= of_trial[i];
        }
#endif

        if (apart) {
            say("  trial %d, arguments:", t);

            for (size_t i = 0; i < strlen(KINDS); ++i) {
                say(" %08x", args[i]);
            }

            say("\n");
#ifdef DISCDIFF_LINKED
            // DISCGATE_PEEK: addresses whose words to print, before the trial and after each side.
            for (const char* p = getenv("DISCGATE_PEEK"); p != nullptr && *p != '\0';) {
                char* end;
                const uint32_t at = strtoul(p, &end, 16) & (kRam - 4);
                say("  word %08x: %08x, disc %08x %08x, C %08x\n",
                    at,
                    *reinterpret_cast<uint32_t*>(&before[at]),
                    again_written[at / Watched::kBlock]
                        ? *reinterpret_cast<uint32_t*>(&again_ram[at])
                        : 0,
                    *reinterpret_cast<uint32_t*>(disc.memory.ram(at)),
                    R32(at));
                p = *end == ',' ? end + 1 : end;
            }
#endif

            if (GUIDED && !senseless && stopped == 0 && guide.without_denormals()) {
                say("  the next is trial %d with a zero for each denormal it loaded\n", t);
                skipped++;
            } else {
#ifdef DISCDIFF_LINKED
                // A number the host cannot hold comes first: what follows from it says nothing more.
                const int which = stopped != 0                 ? kWrong
                                  : (seen & 1u << kNan) != 0   ? kNan
                                  : (seen & 1u << kWrong) != 0 ? kWrong
                                  : (seen & 1u << kLane) != 0  ? kLane
                                                               : kLastPlace;

                if (!senseless) {
                    kinds_of[which]++;
                    printf(
                        "  ^ %s\n",
                        which == kNan     ? "nan"
                        : which == kWrong ? "wrong"
                        : which == kLane  ? "a fourth lane"
                                          : "last place"
                    );
                }

                if (which != kWrong && !senseless && kinds_of[which] < 40) {
                    copy_written(openrac_guest_base, before.data(), false, true);
                    watched[1].watch();
                    continue;
                }
#endif
                (senseless ? skipped : bad)++;
            }
        } else {
            same++;
        }

        copy_written(openrac_guest_base, before.data(), false, true);
        watched[1].watch();
    }

    bad += guide.repeat;  // a trial differed, and none was left to say why

    if (!GROUPS.empty()) {
        search.report(disc);
        report(disc, search.clean, 0, skipped);
        return search.clean == 0;
    }

#ifdef DISCDIFF_LINKED
    {
        disc.cover = judged;
        const Coverage own = coverage(disc, ENTRY, SIZE);
        printf(
            "@case\t%s\t%d\t%d\t%d\t%d\t%d\t%u\t%u\t%s\t%d/%d/%d\t%d\n",
            NAME,
            same,
            kinds_of[kWrong],
            kinds_of[kNan],
            kinds_of[kLastPlace],
            skipped,
            own.ran,
            SIZE / 4,
            own.missed.substr(0, 400).c_str(),
            left[0],
            left[1],
            left[2],
            kinds_of[kLane]
        );
        fflush(nullptr);
        _exit(0);
    }
#endif
    report(disc, same, bad, skipped);
    return bad != 0 || same == 0;
}
