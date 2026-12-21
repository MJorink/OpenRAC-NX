// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "log.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "common/crash.h"
#include "common/env.h"
#include "common/line_ring.h"

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#if defined(__SWITCH__)
#include <atomic>
#include <condition_variable>
#include <thread>

#include <switch.h>
#endif

namespace openrac::log {
namespace {

namespace fs = std::filesystem;

// Returns the level OPENRAC_LOG names: debug or verbose, and Info for any other value or none.
Level initial_level() {
    const std::optional<std::string_view> named = env::value(env::Var::Log);

    // Each of the two levels below Info is named by its whole word, nothing else.
    if (named == "debug") {
        return Level::Debug;
    }

    // Verbose, the level between Debug and Info.
    if (named == "verbose") {
        return Level::Verbose;
    }

    return Level::Info;
}

// Returns the level the log keeps, read from OPENRAC_LOG at the first call. Read there rather than
// at static initialisation, so that env's one reading of the environment is not taken before main.
Level& current_level() {
    static Level level = initial_level();
    return level;
}

std::string find_home() {
#if defined(_WIN32)
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    std::string h = home != nullptr ? home : "";
    while (h.size() > 1 && (h.back() == '/' || h.back() == '\\')) {
        h.pop_back();
    }
    // A home of "/" (a service account) would turn every path into ~: none then.
    return h.size() > 1 ? h : std::string();
}

std::mutex g_lock;
std::FILE* g_file = nullptr;
int g_fd = -1;
std::size_t g_written = 0;
bool g_limit_told = false;

// The last lines, for a crash report (200 lines of up to 300 bytes: 60 KB, kept from the start).
LineRing<200, 300> g_recent;

// The header, kept in a buffer of its own so the crash handler reads it without allocating.
std::string g_header;
char g_header_copy[8192];
std::size_t g_header_length = 0;

const char* prefix(Level level) {
    switch (level) {
        case Level::Debug:
            return "debug";
        case Level::Verbose:
            return "verbose";
        case Level::Info:
            return "info";
        case Level::Warn:
            return "warning";
        case Level::Error:
            return "error";
    }
    return "?";
}

#if defined(__SWITCH__)
// The Switch: a thread of its own writes the lines. Each line's write and flush is a file-system
// request to the SD card that took milliseconds; on the game thread or the render worker a burst
// of them was a hitch (dk-52: the 26 lines of the dk pass report every 10 s held the render worker
// 60-90 ms, a dropped frame each time). The callers only append to `g_pending`.
//
// Locks, always taken in this order: g_lock (callers), g_io (whoever writes or swaps the file),
// g_pending_lock (the queue). The writer never takes g_lock. close_file and open_file run under
// g_lock and g_io, so the writer's batch in progress lands in the file it was meant for first.
std::mutex g_io;
std::mutex g_pending_lock;
std::condition_variable g_pending_wake;
std::string g_pending;
bool g_writer_stopping = false;
std::thread g_writer;
std::atomic<bool> g_writer_stopped{false};

// Writes what is queued to the file. Holds g_io.
void write_pending() {
    std::string batch;
    {
        const std::lock_guard queue(g_pending_lock);
        batch.swap(g_pending);
    }
    if (g_file != nullptr && !batch.empty()) {
        std::fwrite(batch.data(), 1, batch.size(), g_file);
        std::fflush(g_file);
    }
}

void writer_loop() {
    // Off the game thread's and the render worker's cores: the highest core the process has.
    u64 allowed = 0;
    if (R_SUCCEEDED(svcGetInfo(&allowed, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0))) {
        for (int core = 3; core >= 0; --core) {
            if (((allowed >> core) & 1) != 0) {
                svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, static_cast<u32>(1u << core));
                break;
            }
        }
    }
    for (;;) {
        bool stopping = false;
        {
            std::unique_lock queue(g_pending_lock);
            g_pending_wake.wait(queue, [] { return g_writer_stopping || !g_pending.empty(); });
            stopping = g_writer_stopping;
        }
        {
            const std::lock_guard io(g_io);
            write_pending();
        }
        if (stopping) {
            return;
        }
    }
}

// The writer must be joined before the program ends: the homebrew loader runs the next program in
// this same process, and a thread never closed keeps its stack mapped (common/parallel.cpp's
// stop_at_exit tells why). Registered during static initialisation, while newlib's 32-handler exit
// table has room.
void stop_writer() {
    // Under the callers' lock: none of them looks at g_writer while it is joined.
    const std::scoped_lock hold(g_lock);
    if (g_writer_stopped.exchange(true)) {
        return;
    }
    {
        const std::lock_guard queue(g_pending_lock);
        g_writer_stopping = true;
    }
    g_pending_wake.notify_all();
    if (g_writer.joinable()) {
        g_writer.join();  // it writes what is queued first
    }
}
const bool g_stop_writer_at_exit = std::atexit(stop_writer) == 0;

// Queues a line; the first one starts the writer. Under g_lock.
void queue_line(std::string_view line) {
    if (!g_writer.joinable() && !g_writer_stopped.load()) {
        const std::lock_guard queue(g_pending_lock);
        if (g_stop_writer_at_exit) {
            g_pending += "[info] log: the lines go to this file from a thread of their own\n";
            g_writer = std::thread(writer_loop);
        } else {
            // No way to join it at exit: written on the caller, as before.
            g_pending += "[warning] log: no room to stop a log writer at exit; lines are written by their callers\n";
            g_writer_stopped = true;
        }
    }
    {
        const std::lock_guard queue(g_pending_lock);
        g_pending.append(line);
        g_pending += '\n';
    }
    if (g_writer.joinable() && !g_writer_stopped.load()) {
        g_pending_wake.notify_one();
    } else {
        const std::lock_guard io(g_io);
        write_pending();
    }
}
#endif

void close_file() {
#if defined(__SWITCH__)
    const std::lock_guard io(g_io);
    write_pending();  // the lines queued for this file
#endif
    if (g_file != nullptr) {
        std::fclose(g_file);
        g_file = nullptr;
        g_fd = -1;
    }
}

void open_file(const char* path, const char* mode) {
    close_file();
    g_written = 0;
    g_limit_told = false;
    if (path != nullptr && path[0] != '\0') {
#if defined(__SWITCH__)
        const std::lock_guard io(g_io);
#endif
        g_file = std::fopen(path, mode);
#if !defined(__SWITCH__)
        g_fd = g_file != nullptr ? fileno(g_file) : -1;
#else
        g_fd = -1; // Switch doesn't have fileno
#endif
    }
}

void to_file(std::string_view line) {
    if (g_file == nullptr) {
        return;
    }
#if defined(__SWITCH__)
    queue_line(line);
#else
    std::fwrite(line.data(), 1, line.size(), g_file);
    std::fputc('\n', g_file);
    std::fflush(g_file);
#endif
    g_written += line.size() + 1;
}

}  // namespace

void set_level(Level level) {
    current_level() = level;
}

Level level() {
    return current_level();
}

const std::string& home() {
    static const std::string h = find_home();
    return h;
}

std::string tidy(std::string_view text) {
    const std::string& h = home();
    std::string out(text);
    if (h.empty()) {
        return out;
    }
    for (std::size_t at = out.find(h); at != std::string::npos; at = out.find(h, at + 1)) {
        // Only the folder itself or a path in it ("/Users/ann" in "/Users/anna" is someone else).
        const std::size_t end = at + h.size();
        if (end == out.size() || out[end] == '/' || out[end] == '\\' || out[end] == ' ' || out[end] == '"' ||
            out[end] == '\'' || out[end] == ':' || out[end] == ',' || out[end] == ')') {
            out.replace(at, h.size(), "~");
        }
    }
    return out;
}

void set_file(const char* path) {
    std::scoped_lock hold(g_lock);
    open_file(path, "a");
}

fs::path session_file(const fs::path& dir, const std::string& name, int n) {
    return n == 0 ? dir / (name + ".log") : dir / (name + "." + std::to_string(n) + ".log");
}

void rotate(const fs::path& dir, const std::string& name, int keep) {
    std::error_code ec;
    if (keep <= 0) {
        fs::remove(session_file(dir, name, 0), ec);
        return;
    }
    fs::remove(session_file(dir, name, keep), ec);
    for (int n = keep - 1; n >= 0; --n) {
        const fs::path from = session_file(dir, name, n);
        if (fs::exists(from, ec)) {
            fs::rename(from, session_file(dir, name, n + 1), ec);
        }
    }
}

bool open_session(const fs::path& dir, const std::string& name, int keep) {
    std::scoped_lock hold(g_lock);
    close_file();
    std::error_code ec;
    fs::create_directories(dir, ec);
    rotate(dir, name, keep);
    open_file(session_file(dir, name, 0).string().c_str(), "w");
    return g_file != nullptr;
}

void header(std::string_view line, bool write_it) {
    const std::string text = tidy(line);
    std::scoped_lock hold(g_lock);
    g_header += text;
    g_header += '\n';
    const std::size_t n = std::min(g_header.size(), sizeof(g_header_copy));
    std::memcpy(g_header_copy, g_header.data(), n);
    g_header_length = n;
    if (write_it) {
        to_file(text);
    }
}

std::string header_text() {
    std::scoped_lock hold(g_lock);
    return g_header;
}

void write(Level level, std::string_view message) {
    std::scoped_lock hold(g_lock);
    std::fprintf(
        stderr, "[%s] %.*s\n", prefix(level), static_cast<int>(message.size()), message.data()
    );
#if defined(__ANDROID__)
    // The game's activity has a stderr that goes nowhere (a windowless program's is read by the
    // launcher): Android's log (logcat) has it too.
    const int priority = level == Level::Error  ? ANDROID_LOG_ERROR
                         : level == Level::Warn ? ANDROID_LOG_WARN
                         : level == Level::Info ? ANDROID_LOG_INFO
                                                : ANDROID_LOG_DEBUG;
    __android_log_print(priority, "OpenRAC", "%.*s", static_cast<int>(message.size()), message.data());
#endif
    std::string line = "[";
    line += prefix(level);
    line += "] ";
    line += message;
    line = tidy(line);
    g_recent.push(line);
    if (g_written >= kSessionFileLimit && level < Level::Warn) {
        if (!g_limit_told) {
            g_limit_told = true;
            to_file("[warning] this session's log reached its limit: from here only warnings and errors are written "
                    "to it (OPENRAC_LOG or a probe left on?)");
        }
        return;
    }
    to_file(line);
}

void flush() {
#if defined(__SWITCH__)
    const std::scoped_lock hold(g_lock);
    const std::lock_guard io(g_io);
    write_pending();
#endif
}

void fatal(std::string_view message) {
    write(Level::Error, message);
    const std::string reason(message);
    crash::report(reason.c_str(), crash::Kind::Fatal);
    std::exit(1);
}

int file_descriptor() {
    return g_fd;
}

std::string_view header_for_crash() {
    return std::string_view(g_header_copy, g_header_length);
}

void recent_lines(void (*emit)(const char*, std::size_t, void*), void* context) {
    g_recent.each([&](const char* text, std::size_t length) { emit(text, length, context); });
}

}  // namespace openrac::log
