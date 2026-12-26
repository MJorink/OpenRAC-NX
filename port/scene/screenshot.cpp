// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "scene/screenshot.h"

#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <functional>
#include <mutex>
#include <stb_image_write.h>
#include <thread>

#include "common/log.h"

namespace openrac::scene {

namespace {

// One thread, so a run's shots are written one at a time, in order.
struct Writer {
    std::mutex lock;
    std::condition_variable wake;
    std::deque<std::function<void()>> jobs;
    bool closing = false;
    std::thread thread{[this] { run(); }};

    ~Writer() { stop(); }

    // Writes what waits and ends the thread; once.
    void stop() {
        if (!thread.joinable()) {
            return;
        }

        {
            const std::lock_guard held(lock);
            closing = true;
        }
        wake.notify_one();
        thread.join();
    }

    void run() {
        std::unique_lock held(lock);

        for (;;) {
            wake.wait(held, [this] { return closing || !jobs.empty(); });

            if (jobs.empty()) {
                return;
            }

            const std::function<void()> job = std::move(jobs.front());
            jobs.pop_front();
            held.unlock();
            job();
            held.lock();
        }
    }
};

#ifdef __SWITCH__
// The thread must end with the program: the homebrew loader unmaps the program's code, and a PNG
// still being encoded then crashed the console's loader (2026-12-26, a shot on a run's last tick).
// The Writer's destructor does not run there: newlib's exit table is full by its first use
// (common/parallel.cpp), so this is registered during static initialisation.
std::atomic<Writer*> g_writer{nullptr};
void stop_at_exit() {
    if (Writer* const made = g_writer.load(std::memory_order_acquire)) {
        made->stop();
    }
}
[[maybe_unused]] const bool g_stop_at_exit = std::atexit(stop_at_exit) == 0;
#endif

}  // namespace

bool write_png(
    const std::string& path, int width, int height, const std::vector<std::uint8_t>& rgba
) {
    return stbi_write_png(path.c_str(), width, height, 4, rgba.data(), width * 4) != 0;
}

void write_png_later(
    std::string path, int width, int height, std::vector<std::uint8_t> rgba, std::string written
) {
    static Writer writer;
#ifdef __SWITCH__
    g_writer.store(&writer, std::memory_order_release);
#endif
    {
        const std::lock_guard held(writer.lock);
        writer.jobs.emplace_back([=, rgba = std::move(rgba)] {
            if (write_png(path, width, height, rgba)) {
                log::info("{}", written);
            } else {
                log::warn("cannot write {}", path);
            }
        });
    }
    writer.wake.notify_one();
}

}  // namespace openrac::scene
