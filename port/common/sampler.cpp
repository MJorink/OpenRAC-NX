// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "common/sampler.h"

#if defined(__linux__) && (defined(__aarch64__) || defined(__x86_64__))
#define OPENRAC_SAMPLER 1
#endif

#if defined(OPENRAC_SAMPLER)
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cxxabi.h>
#include <dlfcn.h>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <pthread.h>
#include <signal.h>
#include <string>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <unordered_map>
#include <utility>
#include <vector>

#include <sys/syscall.h>

// glibc before 2.35 names the thread of SIGEV_THREAD_ID only by its union member.
#if !defined(sigev_notify_thread_id)
#define sigev_notify_thread_id _sigev_un._tid
#endif
#endif
#if defined(__SWITCH__) && !defined(OPENRAC_SAMPLER)
#include <switch.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "common/log.h"
#endif

namespace openrac::sampler {

#if defined(OPENRAC_SAMPLER)
namespace {

constexpr std::size_t kThreads = 4;           // threads sampled at once, at most
constexpr std::uint32_t kSamples = 1u << 18;  // a thread's samples kept: over four minutes
constexpr long kIntervalNs = 1'000'000;       // one sample a millisecond of processor time
constexpr std::size_t kShown = 30;            // functions listed per thread

// One sampled thread. The signal handler finds its slot by the thread's id and appends the
// interrupted instruction's address and the return address register's (aarch64; 0 elsewhere);
// everything else happens outside the handler.
struct Slot {
    std::atomic<pid_t> tid{0};
    const char* name = nullptr;
    timer_t timer{};
    std::atomic<bool> left_out{false};  // leave_out()
    std::atomic<std::uint32_t> count{0};
    std::unique_ptr<std::uintptr_t[]> pcs;
    std::unique_ptr<std::uintptr_t[]> returns;
};

// Never destroyed: a timer's signal can still arrive while the program's statics go at exit, and
// the handler then wrote through a sample buffer already freed (a crash on closing the game
// during a recording).
std::array<Slot, kThreads>& g_slots = *new std::array<Slot, kThreads>;
std::atomic<bool> g_running{false};
std::atomic<unsigned> g_epoch{0};  // a new one each start: threads arm again
std::mutex g_mutex;                // start, stop and arming, never the handler

pid_t thread_id() {
    return static_cast<pid_t>(syscall(SYS_gettid));
}

std::uintptr_t interrupted_pc(void* context) {
    const auto* uc = static_cast<const ucontext_t*>(context);
#if defined(__aarch64__)
    return static_cast<std::uintptr_t>(uc->uc_mcontext.pc);
#else
    return static_cast<std::uintptr_t>(uc->uc_mcontext.gregs[REG_RIP]);
#endif
}

// Where the interrupted function returns to, when the processor keeps it in a register: a leaf
// function's caller (memcpy's, say). 0 where it is on the stack instead.
std::uintptr_t interrupted_return(void* context) {
#if defined(__aarch64__)
    return static_cast<std::uintptr_t>(
        static_cast<const ucontext_t*>(context)->uc_mcontext.regs[30]
    );
#else
    (void)context;
    return 0;
#endif
}

// Async-signal-safe: atomics, a system call and a store into memory made beforehand.
void on_signal(int, siginfo_t*, void* context) {
    if (!g_running.load(std::memory_order_relaxed)) {
        return;
    }
    const pid_t tid = thread_id();
    for (Slot& slot : g_slots) {
        if (slot.tid.load(std::memory_order_relaxed) == tid) {
            if (slot.left_out.load(std::memory_order_relaxed)) {
                return;
            }
            const std::uint32_t at = slot.count.fetch_add(1, std::memory_order_relaxed);
            if (at < kSamples) {
                slot.pcs[at] = interrupted_pc(context);
                slot.returns[at] = interrupted_return(context);
            }
            return;
        }
    }
}

// The handler stays installed once it is: a late signal after stop() must not end the program,
// which SIGPROF's default action would.
void install_handler() {
    static const bool installed = [] {
        struct sigaction action{};
        action.sa_sigaction = on_signal;
        action.sa_flags = SA_SIGINFO | SA_RESTART;
        sigemptyset(&action.sa_mask);
        return sigaction(SIGPROF, &action, nullptr) == 0;
    }();
    (void)installed;
}

// A function's name for the report: demangled, or the library and offset when it has no symbol.
std::string function_name(std::uintptr_t pc) {
    Dl_info info{};
    if (dladdr(reinterpret_cast<void*>(pc), &info) == 0) {
        return "(unknown)";
    }
    std::string library = info.dli_fname != nullptr ? info.dli_fname : "?";
    library = library.substr(library.find_last_of('/') + 1);
    if (info.dli_sname == nullptr) {
        return std::format("({} without a symbol)", library);
    }
    int status = 0;
    const std::unique_ptr<char, decltype(&std::free)> demangled(
        abi::__cxa_demangle(info.dli_sname, nullptr, nullptr, &status), &std::free
    );
    std::string name = status == 0 && demangled ? demangled.get() : info.dli_sname;
    // Template and argument lists make lines too long to read; the name says enough.
    if (name.size() > 70) {
        name = name.substr(0, 67) + "...";
    }
    return std::format("{} ({})", name, library);
}

}  // namespace

bool available() {
    return true;
}

void start() {
    const std::lock_guard lock(g_mutex);
    if (g_running) {
        return;
    }
    install_handler();
    for (Slot& slot : g_slots) {
        if (!slot.pcs) {
            slot.pcs = std::make_unique<std::uintptr_t[]>(kSamples);
            slot.returns = std::make_unique<std::uintptr_t[]>(kSamples);
        }
        slot.count = 0;
        slot.left_out = false;
        slot.tid = 0;
        slot.name = nullptr;
    }
    ++g_epoch;
    g_running = true;
}

void note_thread(const char* name) {
    if (!g_running.load(std::memory_order_relaxed)) {
        return;
    }
    thread_local unsigned armed = 0;
    const unsigned epoch = g_epoch.load();
    if (armed == epoch) {
        return;
    }
    const std::lock_guard lock(g_mutex);
    armed = epoch;
    if (!g_running) {
        return;
    }
    const auto free =
        std::find_if(g_slots.begin(), g_slots.end(), [](const Slot& s) { return s.tid == 0; });
    clockid_t clock{};
    if (free == g_slots.end() || pthread_getcpuclockid(pthread_self(), &clock) != 0) {
        return;
    }
    sigevent event{};
    event.sigev_notify = SIGEV_THREAD_ID;
    event.sigev_signo = SIGPROF;
    event.sigev_notify_thread_id = thread_id();
    timer_t timer{};
    if (timer_create(clock, &event, &timer) != 0) {
        return;
    }
    free->name = name;
    free->timer = timer;
    free->tid = thread_id();  // the handler counts from here
    itimerspec every{};
    every.it_interval.tv_nsec = kIntervalNs;
    every.it_value.tv_nsec = kIntervalNs;
    timer_settime(timer, 0, &every, nullptr);
}

void leave_out(bool out) {
    if (!g_running.load(std::memory_order_relaxed)) {
        return;
    }
    const pid_t tid = thread_id();
    for (Slot& slot : g_slots) {
        if (slot.tid.load(std::memory_order_relaxed) == tid) {
            slot.left_out.store(out, std::memory_order_relaxed);
            return;
        }
    }
}

std::string recent_stacks(double) {
    return {};
}

std::string stop() {
    const std::lock_guard lock(g_mutex);
    if (!g_running) {
        return {};
    }
    g_running = false;
    std::string out;
    std::unordered_map<std::uintptr_t, std::string> names;  // each address's function, once
    for (Slot& slot : g_slots) {
        if (slot.tid == 0) {
            continue;
        }
        timer_delete(slot.timer);
        const std::uint32_t taken = std::min(slot.count.load(), kSamples);
        const std::uint32_t lost = slot.count.load() - taken;
        slot.tid = 0;
        if (taken == 0) {
            continue;
        }
        auto name_of = [&names](std::uintptr_t pc) -> const std::string& {
            auto found = names.find(pc);
            if (found == names.end()) {
                found = names.emplace(pc, function_name(pc)).first;
            }
            return found->second;
        };
        // Each sample to its function's name; a function without a symbol (a library's memcpy, one
        // of our static functions) also by the function it returns to, which names the work.
        std::map<std::string, std::uint32_t> by_name;
        for (std::uint32_t i = 0; i < taken; ++i) {
            const std::string& name = name_of(slot.pcs[i]);
            if (slot.returns[i] != 0 && name.ends_with("without a symbol)")) {
                ++by_name[std::format("{} from {}", name, name_of(slot.returns[i]))];
            } else {
                ++by_name[name];
            }
        }
        std::vector<std::pair<std::string, std::uint32_t>> ranked(by_name.begin(), by_name.end());
        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
            return a.second > b.second;
        });
        if (out.empty()) {
            out += "\n## Hot functions (the processor time in each function itself, sampled once "
                   "a millisecond of the thread's own time)\n";
        }
        out += std::format(
            "\n{} thread, {} samples{}:\n\n```\n",
            slot.name != nullptr ? slot.name : "?",
            taken,
            lost > 0 ? std::format(" ({} more not kept)", lost) : std::string()
        );
        for (std::size_t k = 0; k < std::min(kShown, ranked.size()); ++k) {
            out += std::format(
                "{:>6.1f}%  {}\n",
                100.0 * static_cast<double>(ranked[k].second) / static_cast<double>(taken),
                ranked[k].first
            );
        }
        out += "```\n";
    }
    return out;
}

#elif defined(__SWITCH__)

// The Switch: OPENRAC_PC_SAMPLES=SECONDS (5..30; off by default). A thread of its own pauses each
// thread that called note_thread once a millisecond of wall time, reads where it was
// (svcGetThreadContext3) and lets it go on at once. Every SECONDS each thread's counts are added
// to sdmc:/switch/openrac/pc-samples.txt (copied with the run's logs, game/common/test_logs.h) by
// address in the executable: the ELF's own addresses, for nm or addr2line on openrac-*.elf. Wall
// time, not processor time: a thread that waits is counted at the system call it waits in. Not
// symbolised here (the executable carries no symbol table) and not part of a capture: start() and
// stop() do nothing, available() is false.

}  // namespace openrac::sampler

// The executable's code (libnx's switch.ld; hidden, so visible only from inside the module).
extern "C" char __code_start[];
extern "C" char __rodata_start[];

namespace openrac::sampler {

namespace {

constexpr std::size_t kThreads = 4;            // threads sampled, at most
constexpr std::uint32_t kTable = 1u << 15;     // distinct addresses a thread's window holds
constexpr std::int64_t kIntervalNs = 1'000'000;  // one sample a millisecond

// Counts by address, open addressing; no allocation once made (the sampler takes no lock a paused
// thread could hold).
struct Table {
    std::unique_ptr<std::uint32_t[]> key{new std::uint32_t[kTable]()};  // address + 1; 0 empty
    std::unique_ptr<std::uint32_t[]> count{new std::uint32_t[kTable]()};
    std::uint32_t dropped = 0;  // samples a full table had no room for
    void add(std::uint32_t address) {
        const std::uint32_t k = address + 1;
        for (std::uint32_t i = (k * 2654435761u) & (kTable - 1), n = 0; n < kTable / 2;
             i = (i + 1) & (kTable - 1), ++n) {
            if (key[i] == k) {
                ++count[i];
                return;
            }
            if (key[i] == 0) {
                key[i] = k;
                count[i] = 1;
                return;
            }
        }
        ++dropped;
    }
    std::vector<std::pair<std::uint32_t, std::uint32_t>> sorted() const {
        std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
        for (std::uint32_t i = 0; i < kTable; ++i) {
            if (key[i] != 0) {
                out.emplace_back(key[i] - 1, count[i]);
            }
        }
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
            return a.second > b.second;
        });
        return out;
    }
    void clear() {
        std::fill(key.get(), key.get() + kTable, 0u);
        dropped = 0;
    }
};

// Call stacks by their return addresses (kDepth, the innermost first; 0 past the chain's end),
// taken only where a thread waits on a contended lock (svcArbitrateLock): who takes the locks the
// threads wait on. Open addressing as Table, no allocation once made.
constexpr std::size_t kDepth = 8;
constexpr std::uint32_t kStacks = 1u << 12;
struct StackTable {
    using Key = std::array<std::uint32_t, kDepth>;
    std::unique_ptr<Key[]> key{new Key[kStacks]()};
    std::unique_ptr<std::uint32_t[]> count{new std::uint32_t[kStacks]()};  // 0 empty
    std::uint32_t dropped = 0;
    void add(const Key& k) {
        std::uint32_t h = 2166136261u;
        for (const std::uint32_t a : k) {
            h = (h ^ a) * 16777619u;
        }
        for (std::uint32_t i = h & (kStacks - 1), n = 0; n < kStacks / 2;
             i = (i + 1) & (kStacks - 1), ++n) {
            if (count[i] == 0) {
                key[i] = k;
                count[i] = 1;
                return;
            }
            if (key[i] == k) {
                ++count[i];
                return;
            }
        }
        ++dropped;
    }
    void clear() {
        std::fill(count.get(), count.get() + kStacks, 0u);
        dropped = 0;
    }
};

struct Slot {
    std::atomic<bool> ready{false};
    const char* name = nullptr;
    Handle handle = INVALID_HANDLE;
    Table pcs, returns;  // where it was; its return address register (the caller, for a leaf)
    StackTable waits;    // the call stacks of its samples in svcArbitrateLock
    std::uint32_t samples = 0, failed = 0, outside = 0;
};

std::array<std::unique_ptr<Slot>, kThreads>& g_slots =
    *new std::array<std::unique_ptr<Slot>, kThreads>;
std::atomic<std::size_t> g_noted{0};
std::mutex g_mutex;  // noting a thread, starting and stopping the sampler thread
Thread g_thread;
bool g_started = false;
std::atomic<bool> g_stopping{false};
thread_local bool t_noted = false;

// The game thread's ("window") last samples (recent_stacks): written by the sampler alone, read by that
// thread itself. An entry being overwritten while it is read only spoils its own line.
struct Recent {
    u64 at = 0;
    StackTable::Key stack{};
};
constexpr std::uint32_t kRecent = 256;
std::array<Recent, kRecent> g_recent;
std::atomic<std::uint32_t> g_recent_next{0};

int window_seconds() {
    static const int s = [] {
        const char* v = std::getenv("OPENRAC_PC_SAMPLES");
        const int asked = v != nullptr ? std::atoi(v) : 0;
        return asked > 0 ? std::clamp(asked, 5, 30) : 0;
    }();
    return s;
}

// `say`: false for the last window, written at exit after the log may be gone.
void write_window(unsigned window, double seconds, bool say = true) {
    const auto code = reinterpret_cast<std::uintptr_t>(__code_start);
    std::FILE* out = std::fopen("sdmc:/switch/openrac/pc-samples.txt", window == 0 ? "w" : "a");
    // One write a window: with newlib's 1 KiB buffer a window was over a hundred SD writes, and in
    // dk-51 every window was followed by 2-4 undrawn ticks (the game thread's log writes wait on
    // the same file system).
    static std::vector<char> buffer(1u << 20);
    if (out != nullptr) {
        std::setvbuf(out, buffer.data(), _IOFBF, buffer.size());
    }
    std::string line;
    const std::size_t noted = g_noted.load(std::memory_order_acquire);
    for (std::size_t s = 0; s < noted; ++s) {
        Slot& slot = *g_slots[s];
        line += std::format(" {} {}/{} failed/{} outside", slot.name, slot.samples, slot.failed,
                            slot.outside);
        if (out != nullptr) {
            std::fprintf(out,
                         "window %u thread %s seconds %.1f samples %u failed %u outside %u "
                         "dropped %u code_start %#lx\n",
                         window, slot.name, seconds, slot.samples, slot.failed, slot.outside,
                         slot.pcs.dropped + slot.returns.dropped, static_cast<unsigned long>(code));
            for (const auto& [address, n] : slot.pcs.sorted()) {
                std::fprintf(out, "pc %x %u\n", address, n);
            }
            for (const auto& [address, n] : slot.returns.sorted()) {
                if (n >= 2) {
                    std::fprintf(out, "lr %x %u\n", address, n);
                }
            }
            // Waits on a lock: "stack COUNT" and the return addresses, innermost first.
            for (std::uint32_t i = 0; i < kStacks; ++i) {
                if (slot.waits.count[i] == 0) {
                    continue;
                }
                std::fprintf(out, "stack %u", slot.waits.count[i]);
                for (const std::uint32_t a : slot.waits.key[i]) {
                    std::fprintf(out, " %x", a);
                }
                std::fprintf(out, "\n");
            }
        }
        slot.pcs.clear();
        slot.returns.clear();
        slot.waits.clear();
        slot.samples = slot.failed = slot.outside = 0;
    }
    if (out != nullptr) {
        std::fclose(out);
    }
    if (say) log::info("pc samples window {} ({:.1f} s) written to sdmc:/switch/openrac/pc-samples.txt:{}",
              window, seconds, line);
}

// OPENRAC_PC_STACKS=FROM-TO[,FROM-TO...]: executable addresses in hex, as nm prints them. A sample
// in one of them adds its call stack, as one in a lock's wait does.
struct StackRange {
    std::uint32_t from = 0, to = 0;
};

std::vector<StackRange> stack_ranges() {
    std::vector<StackRange> ranges;
    const char* v = std::getenv("OPENRAC_PC_STACKS");
    while (v != nullptr && *v != '\0') {
        char* end = nullptr;
        const unsigned long from = std::strtoul(v, &end, 16);
        if (end == v || *end != '-') {
            break;
        }
        const unsigned long to = std::strtoul(end + 1, &end, 16);
        ranges.push_back({static_cast<std::uint32_t>(from), static_cast<std::uint32_t>(to)});
        v = *end == ',' ? end + 1 : nullptr;
    }
    return ranges;
}

void run(void*) {
    const std::vector<StackRange> ranges = stack_ranges();
    const auto code = reinterpret_cast<std::uintptr_t>(__code_start);
    const auto code_end = reinterpret_cast<std::uintptr_t>(__rodata_start);
    const auto wait_at = reinterpret_cast<std::uintptr_t>(&svcArbitrateLock);
    const u64 ticks_a_window = armNsToTicks(static_cast<u64>(window_seconds()) * 1'000'000'000ull);
    u64 window_start = armGetSystemTick();
    unsigned window = 0;
    while (!g_stopping.load(std::memory_order_acquire)) {
        svcSleepThread(kIntervalNs);
        const std::size_t noted = g_noted.load(std::memory_order_acquire);
        for (std::size_t s = 0; s < noted; ++s) {
            Slot& slot = *g_slots[s];
            ThreadContext context;
            if (R_FAILED(svcSetThreadActivity(slot.handle, ThreadActivity_Paused))) {
                ++slot.failed;
                continue;
            }
            const Result read = svcGetThreadContext3(&context, slot.handle);
            if (R_FAILED(read)) {
                svcSetThreadActivity(slot.handle, ThreadActivity_Runnable);
                ++slot.failed;
                continue;
            }
            ++slot.samples;
            const std::uintptr_t pc = context.pc.x;
            if (pc < code || pc >= code_end) {
                ++slot.outside;
            } else {
                slot.pcs.add(static_cast<std::uint32_t>(pc - code));
            }
            const std::uintptr_t lr = context.lr;
            if (lr >= code && lr < code_end) {
                slot.returns.add(static_cast<std::uint32_t>(lr - code));
            }
            if (std::string_view(slot.name) == "window") {
                Recent& r = g_recent[g_recent_next.load(std::memory_order_relaxed) % kRecent];
                r.at = armGetSystemTick();
                r.stack = {};
                r.stack[0] = pc >= code && pc < code_end ? static_cast<std::uint32_t>(pc - code) : 0;
                std::uintptr_t fp = context.fp, last = context.sp;
                for (std::size_t d = 1; d < kDepth; ++d) {
                    if ((fp & 15) != 0 || fp < last || fp >= context.sp + (1u << 20)) {
                        break;
                    }
                    const auto* record = reinterpret_cast<const std::uintptr_t*>(fp);
                    const std::uintptr_t ret = record[1];
                    if (ret < code || ret >= code_end) {
                        break;
                    }
                    r.stack[d] = static_cast<std::uint32_t>(ret - code);
                    last = fp + 16;
                    fp = record[0];
                }
                g_recent_next.fetch_add(1, std::memory_order_release);
            }
            const bool asked = std::any_of(ranges.begin(), ranges.end(), [&](const StackRange& r) {
                return pc >= code + r.from && pc < code + r.to;
            });
            // In a contended lock's wait, or where OPENRAC_PC_STACKS asks: the chain of frame records from fp (GCC keeps one in
            // every function that calls another), read while the thread is still paused. Each fp
            // must lie above the last, within a megabyte of the thread's sp, and be 16-aligned.
            if ((asked || (pc >= wait_at && pc < wait_at + 16)) && lr >= code && lr < code_end) {
                StackTable::Key key{};
                key[0] = static_cast<std::uint32_t>(lr - code);
                std::uintptr_t fp = context.fp, last = context.sp;
                for (std::size_t d = 1; d < kDepth; ++d) {
                    if ((fp & 15) != 0 || fp < last || fp >= context.sp + (1u << 20)) {
                        break;
                    }
                    const auto* record = reinterpret_cast<const std::uintptr_t*>(fp);
                    const std::uintptr_t ret = record[1];
                    if (ret < code || ret >= code_end) {
                        break;
                    }
                    key[d] = static_cast<std::uint32_t>(ret - code);
                    last = fp + 16;
                    fp = record[0];
                }
                slot.waits.add(key);
            }
            svcSetThreadActivity(slot.handle, ThreadActivity_Runnable);
        }
        if (const u64 now = armGetSystemTick(); now - window_start >= ticks_a_window) {
            write_window(window++, static_cast<double>(armTicksToNs(now - window_start)) / 1e9);
            window_start = armGetSystemTick();
        }
    }
    // The last stretch, cut short by the exit: written too when a second or more (dk-25: the
    // fight that ended a run fell in it and was lost). It ends with the shutdown's own samples.
    if (const u64 last = armGetSystemTick() - window_start; last >= armNsToTicks(1'000'000'000ull)) {
        write_window(window, static_cast<double>(armTicksToNs(last)) / 1e9, false);
    }
}

// Joined before the program ends, as the pool's helpers are (common/parallel.cpp: a thread never
// closed leaves its stack mapped away for the next program the loader runs in this process).
// Registered during static initialisation, while newlib's exit table has room.
void stop_at_exit() {
    const std::lock_guard lock(g_mutex);
    if (g_started) {
        g_stopping.store(true, std::memory_order_release);
        threadWaitForExit(&g_thread);
        threadClose(&g_thread);
        g_started = false;
    }
}
const bool g_stop_at_exit = std::atexit(stop_at_exit) == 0;

void start_sampler() {
    if (!g_stop_at_exit) {
        log::warn("pc samples: no room to stop the sampler at exit; not started");
        return;
    }
    // The highest core the process may use (the pool's helper's: idle but for the poses).
    u64 allowed = 0;
    int core = -2;
    if (R_SUCCEEDED(svcGetInfo(&allowed, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0))) {
        for (int c = 31; c >= 0; --c) {
            if ((allowed & (1ull << c)) != 0) {
                core = c;
                break;
            }
        }
    }
    // Above the game's threads, so that a paused thread is let go at once.
    Result made = threadCreate(&g_thread, run, nullptr, nullptr, 0x10000, 0x20, core);
    if (R_FAILED(made)) {
        made = threadCreate(&g_thread, run, nullptr, nullptr, 0x10000, 0x2B, core);
    }
    if (R_FAILED(made) || R_FAILED(threadStart(&g_thread))) {
        log::warn("pc samples: cannot start the sampler thread (result {:#x})", made);
        if (R_SUCCEEDED(made)) {
            threadClose(&g_thread);
        }
        return;
    }
    g_started = true;
    log::info("pc samples: every {} s to sdmc:/switch/openrac/pc-samples.txt (OPENRAC_PC_SAMPLES, "
              "1 kHz wall time, core {}; code at {:#x})",
              window_seconds(), core, reinterpret_cast<std::uintptr_t>(__code_start));
}

}  // namespace

std::string recent_stacks(double milliseconds) {
    std::string out;
    const u64 from = armGetSystemTick() - armNsToTicks(static_cast<u64>(milliseconds * 1e6));
    const std::uint32_t end = g_recent_next.load(std::memory_order_acquire);
    for (std::uint32_t i = end > kRecent ? end - kRecent : 0; i < end; ++i) {
        const Recent& r = g_recent[i % kRecent];
        if (r.at < from) {
            continue;
        }
        out += std::format(" {:x}", r.stack[0]);
        for (std::size_t d = 1; d < kDepth && r.stack[d] != 0; ++d) {
            out += std::format("<{:x}", r.stack[d]);
        }
    }
    return out;
}

bool available() {
    return false;
}

void start() {}

void note_thread(const char* name) {
    if (t_noted || window_seconds() == 0) {
        return;
    }
    t_noted = true;
    const std::lock_guard lock(g_mutex);
    const std::size_t n = g_noted.load(std::memory_order_relaxed);
    if (n == kThreads) {
        return;
    }
    auto slot = std::make_unique<Slot>();
    slot->name = name;
    slot->handle = threadGetCurHandle();
    g_slots[n] = std::move(slot);
    g_noted.store(n + 1, std::memory_order_release);
    log::info("pc samples: thread {} noted", name);
    if (!g_started && !g_stopping.load(std::memory_order_acquire)) {
        start_sampler();
    }
}

void leave_out(bool) {}

std::string stop() {
    return {};
}

#else

bool available() {
    return false;
}

void start() {}

void note_thread(const char*) {}

void leave_out(bool) {}

std::string recent_stacks(double) {
    return {};
}

std::string stop() {
    return {};
}

#endif

}  // namespace openrac::sampler
