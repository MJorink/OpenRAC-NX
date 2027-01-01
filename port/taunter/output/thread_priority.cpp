// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The systems' ways (thread_priority.h).

#include "taunter/output/thread_priority.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#elif defined(__APPLE__)
#include <pthread.h>
#include <sys/qos.h>
#elif defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace openrac::taunter {

#if defined(_WIN32)
namespace {

// The library's two functions, by hand: it is loaded when it is needed, so that a Windows without it starts.
using SetCharacteristics = HANDLE(WINAPI*)(LPCWSTR task, LPDWORD index);
using RevertCharacteristics = BOOL(WINAPI*)(HANDLE task);

// Returns the function called `name` of `library`, or null.
template <typename Function>
Function find(HMODULE library, const char* name) {
    return reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(library, name)));
}

}  // namespace
#endif

AudioPriority::AudioPriority([[maybe_unused]] const std::function<void()>& other_way) {
#if defined(_WIN32)
    // What Windows has for sound: its multimedia scheduler runs such a thread in the real-time range, where
    // no other program's threads come before it, however high their own priority in theirs.
    const HMODULE library = LoadLibraryExW(L"avrt.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

    if (library != nullptr) {
        const auto set = find<SetCharacteristics>(library, "AvSetMmThreadCharacteristicsW");
        DWORD index = 0;

        m_library = library;
        m_task = set != nullptr ? set(L"Pro Audio", &index) : nullptr;
    }

    // Its service is off, or it has too many: the most a thread can ask for itself.
    if (m_task == nullptr) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    }
#elif defined(__APPLE__)
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#elif defined(__linux__)
    // What Android gives a thread that plays sound. On a desktop it is allowed to few programs.
    constexpr int kUrgentAudio = -19;

    if (setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), kUrgentAudio) != 0
        && other_way) {
        other_way();
    }
#endif
}

AudioPriority::~AudioPriority() {
#if defined(_WIN32)
    const auto library = static_cast<HMODULE>(m_library);

    // Before the thread ends, as Windows asks for it.
    if (m_task != nullptr) {
        if (const auto revert =
                find<RevertCharacteristics>(library, "AvRevertMmThreadCharacteristics")) {
            revert(m_task);
        }
    }

    if (library != nullptr) {
        FreeLibrary(library);
    }
#endif
}

}  // namespace openrac::taunter
