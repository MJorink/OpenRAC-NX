// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// RenderWorker's bounded handoff and exception boundary.
#include "game/common/frontend/render_worker.h"

#include <exception>
#include <format>
#include <stdexcept>
#include <string_view>
#include <typeinfo>
#include <utility>

#include "common/breadcrumbs.h"
#include "common/crash.h"
#include "common/profiler.h"
#include "common/log.h"
#include "common/timing_samples.h"
#include "game/common/frontend/tick_phases.h"
#ifdef __SWITCH__
#include <switch.h>
#endif

namespace openrac::frontend {

namespace {

// Keep a diagnostic available if exception formatting runs out of memory.
const char* failure_message(const std::string& message) {
    return message.empty() ? "render job failed while formatting its exception" : message.c_str();
}

// Reports a job failure without letting diagnostic formatting escape the worker.
std::string report_failure(
    std::int64_t frame, std::source_location submitted_at, const char* type, const char* message
) {
    crash::breadcrumb(crash::BreadcrumbThread::Render, "render job failed", frame);
    std::string diagnostic;
    try {
        std::string_view source = submitted_at.file_name();
        if (const auto separator = source.find_last_of("/\\");
            separator != std::string_view::npos) {
            source.remove_prefix(separator + 1);
        }
        diagnostic = std::format(
            "render job for frame {} submitted from {} ({}:{}) threw {}: {}",
            frame < 0 ? "unspecified" : std::to_string(frame),
            submitted_at.function_name(),
            source,
            submitted_at.line(),
            type,
            *message == '\0' ? "exception provided no message" : message
        );
    } catch (...) {
        // The crash reporter and caller can both use the fallback message.
    }
    crash::report(failure_message(diagnostic), crash::Kind::Exception);
    return diagnostic;
}

// Captures the producer's arithmetic mode before the worker can run any renderer calculations.
std::fenv_t capture_environment() {
    std::fenv_t environment{};

    // A default worker mode can change culling, interpolation and uniform values on Windows.
    if (std::fegetenv(&environment) != 0) {
        throw std::runtime_error("cannot capture render floating-point environment");
    }

    return environment;
}

// The core a worker with `placement` goes to, chosen on the creating thread: -1 to stay.
int choose_core(const RenderWorker::Placement& placement) {
    if (!placement.move) {
        return -1;
    }
#ifdef __SWITCH__
    // The cores this process may run on, and the creating thread's own.
    u64 allowed = 0;
    if (R_FAILED(svcGetInfo(&allowed, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0))) {
        log::warn("render worker: the process's cores are unknown; the worker stays where it starts");
        return -1;
    }
    const int creator = static_cast<int>(svcGetCurrentProcessorNumber());
    int core = placement.core;
    if (core < 0) {
        for (int c = 0; c < 32; ++c) {
            if (((allowed >> c) & 1) != 0 && c != creator) {
                core = c;
                break;
            }
        }
    }
    if (core < 0 || core >= 32 || ((allowed >> core) & 1) == 0) {
        log::warn(
            "render worker: no core to move to (asked {}, allowed mask {:#x}, game thread on {}); "
            "it stays where it starts",
            placement.core, allowed, creator
        );
        return -1;
    }
    log::info(
        "render worker: moving to core {} (allowed mask {:#x}, game thread on core {})",
        core, allowed, creator
    );
    return core;
#else
    return -1;
#endif
}

// Moves the calling (worker) thread to `core`; a failure leaves it where it is.
void move_to_core(int core) {
    if (core < 0) {
        return;
    }
#ifdef __SWITCH__
    const Result result = svcSetThreadCoreMask(CUR_THREAD_HANDLE, core, static_cast<u32>(1u << core));
    if (R_FAILED(result)) {
        log::warn("render worker: cannot move to core {} (result {:#x})", core, result);
    } else {
        log::info("render worker: running on core {}", svcGetCurrentProcessorNumber());
    }
#endif
}

// OPENRAC_TICK_PHASES: the worker's side, on the worker. Every N render jobs one line: how long a
// job waited after it was handed over, how long it ran, and handed over to done; how many took
// longer than a tick (the game thread then waits for them, or a tick's frame is left out).
void note_job(std::chrono::steady_clock::time_point queued, std::chrono::steady_clock::time_point started,
              std::chrono::steady_clock::time_point done) {
    const int every = tick_phases::every();
    if (every == 0) {
        return;
    }
    static TimingSamples wait, run, total;
    const auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
    wait.add(ms(started - queued));
    run.add(ms(done - started));
    total.add(ms(done - queued));
    if (run.values.size() < static_cast<std::size_t>(every)) {
        return;
    }
    log::info("render worker over {} jobs (ms mean/p95/max): start wait {:.3f}/{:.3f}/{:.3f}; recording {:.3f}/{:.3f}/{:.3f}, "
              "over 16.7 ms {}; handed over to done {:.3f}/{:.3f}/{:.3f}, over 16.7 ms {}",
              run.values.size(), wait.mean(), wait.p95(), wait.maximum(), run.mean(), run.p95(), run.maximum(),
              run.over(16.7), total.mean(), total.p95(), total.maximum(), total.over(16.7));
    wait.clear();
    run.clear();
    total.clear();
}

}  // namespace

RenderWorker::RenderWorker() : RenderWorker(Placement{}) {}

RenderWorker::RenderWorker(Placement placement)
    : m_environment(capture_environment()),
      m_core(choose_core(placement)),
      m_thread([this] { run(); }) {}

RenderWorker::~RenderWorker() {
    {
        std::unique_lock lock(m_mutex);
        m_changed.wait(lock, [this] { return !m_busy; });
        m_stopping = true;
    }
    m_changed.notify_one();
    m_thread.join();
}

bool RenderWorker::submit(
    std::function<void()> job,
    std::string& error,
    std::int64_t frame,
    std::source_location submitted_at
) {
    const profiling::Zone trace("Render handoff");
    // An empty function cannot wake a consumer waiting for an owned job.
    if (!job) {
        error = "empty render job";
        return false;
    }

    std::unique_lock lock(m_mutex);
    m_changed.wait(lock, [this] { return !m_busy; });

    // A failed renderer cannot accept another snapshot.
    if (m_failure) {
        error = failure_message(*m_failure);
        return false;
    }

    m_job = std::move(job);
    m_frame = frame;
    m_submitted_at = submitted_at;
    m_queued = std::chrono::steady_clock::now();
    m_busy = true;
    crash::breadcrumb(crash::BreadcrumbThread::Main, "render job queued", frame);
    lock.unlock();
    m_changed.notify_all();
    return true;
}

bool RenderWorker::finish(std::string& error) {
    const profiling::Zone trace("Render completion wait", profiling::ZoneColour::Idle);
    std::unique_lock lock(m_mutex);
    m_changed.wait(lock, [this] { return !m_busy; });
    error = m_failure ? failure_message(*m_failure) : "";
    return !m_failure;
}

bool RenderWorker::ready_until(std::chrono::steady_clock::time_point deadline) {
    const profiling::Zone trace("Render readiness wait", profiling::ZoneColour::Idle);
    std::unique_lock lock(m_mutex);
    return m_changed.wait_until(lock, deadline, [this] { return !m_busy; });
}

void RenderWorker::run() {
    profiling::thread_name("Render");
    // A render fault needs its own alternate signal stack on POSIX hosts.
    crash::prepare_thread();
    // Off the game thread's core first, when asked (Placement).
    move_to_core(m_core);

    // Destruction ends the loop after the final accepted snapshot has completed.
    for (;;) {
        std::unique_lock lock(m_mutex);
        {
            const profiling::Zone trace("Render worker idle", profiling::ZoneColour::Idle);
            m_changed.wait(lock, [this] { return m_stopping || static_cast<bool>(m_job); });
        }

        // Shutdown follows completion, so no snapshot is discarded.
        if (m_stopping) {
            return;
        }

        auto job = std::exchange(m_job, {});
        const auto frame = m_frame;
        const auto submitted_at = m_submitted_at;
        const auto queued = m_queued;
        lock.unlock();
        std::optional<std::string> failure;
        const crash::BreadcrumbScope breadcrumbs(crash::BreadcrumbThread::Render, frame);
        crash::breadcrumb(crash::BreadcrumbThread::Render, "render job started", frame);

        // Render failures return to the producer instead of escaping the thread entry point.
        try {
            // Every snapshot uses the same rounding and denormal handling as synchronous recording.
            if (std::fesetenv(&m_environment) != 0) {
                throw std::runtime_error("cannot restore render floating-point environment");
            }

            const profiling::Zone trace("Render snapshot");
            const auto started = std::chrono::steady_clock::now();
            job();
            note_job(queued, started, std::chrono::steady_clock::now());
        } catch (const std::exception& exception) {
            failure =
                report_failure(frame, submitted_at, typeid(exception).name(), exception.what());
        } catch (...) {
            failure = report_failure(
                frame, submitted_at, "a non-standard exception", "no diagnostic message available"
            );
        }

        // Release captured owners before publishing completion.
        job = {};
        crash::breadcrumb(crash::BreadcrumbThread::Render, "render job finished", frame);
        lock.lock();
        m_failure = std::move(failure);
        m_busy = false;
        lock.unlock();
        m_changed.notify_all();
    }
}

}  // namespace openrac::frontend
