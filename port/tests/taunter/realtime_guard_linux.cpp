// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The guard on Linux with glibc (realtime_guard.h): functions of the C library's names, which the
// test program and the libraries it loads call in place of the library's own. Each notes the call
// and goes on to the next function of its name. A sanitizer has its own in their place, so there
// are none then.

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define OPENRAC_SANITIZED 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define OPENRAC_SANITIZED 1
#endif

#include <cstdio>

#if defined(__GLIBC__) && !defined(OPENRAC_SANITIZED)

#include <cstdarg>
#include <cstddef>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <time.h>
#include <unistd.h>

#include "tests/taunter/realtime_guard.h"

using openrac::test::Fault;
using openrac::test::note_fault;

namespace {

// Returns the library's own function `name`, of the type `Function`, kept in `kept`. No static
// value of its own: its first use would call __cxa_guard_acquire below.
template <typename Function>
Function* next(const char* name, Function*& kept) noexcept {
    // Looked for once. Two threads that both look find the same.
    if (kept == nullptr) {
        kept = reinterpret_cast<Function*>(dlsym(RTLD_NEXT, name));
    }

    return kept;
}

}  // namespace

// Defines `name` as a function that notes `fault` and calls the library's own. `result`, `parameters`
// and `arguments` are the library's; `throws` is its exception specification.
// NOLINTBEGIN(cppcoreguidelines-macro-usage): a definition cannot be made by a function
#define OPENRAC_WATCH(fault, result, name, parameters, arguments, throws)                          \
    extern "C" result name parameters throws {                                                     \
        static constinit result(*kept) parameters = nullptr;                                       \
                                                                                                   \
        note_fault(fault, #name);                                                                  \
                                                                                                   \
        return next(#name, kept) arguments;                                                        \
    }
// NOLINTEND(cppcoreguidelines-macro-usage)

// ---- The heap: glibc's own names, since dlsym may allocate ----

extern "C" void* __libc_malloc(std::size_t size) noexcept;
extern "C" void* __libc_calloc(std::size_t count, std::size_t size) noexcept;
extern "C" void* __libc_realloc(void* memory, std::size_t size) noexcept;
extern "C" void __libc_free(void* memory) noexcept;

extern "C" void* malloc(std::size_t size) noexcept {
    note_fault(Fault::Heap, "malloc");

    return __libc_malloc(size);
}

extern "C" void* calloc(std::size_t count, std::size_t size) noexcept {
    note_fault(Fault::Heap, "calloc");

    return __libc_calloc(count, size);
}

extern "C" void* realloc(void* memory, std::size_t size) noexcept {
    note_fault(Fault::Heap, "realloc");

    return __libc_realloc(memory, size);
}

extern "C" void free(void* memory) noexcept {
    note_fault(Fault::Heap, "free");
    __libc_free(memory);
}

// ---- Locks, and waiting ----

OPENRAC_WATCH(Fault::Lock, int, pthread_mutex_lock, (pthread_mutex_t * mutex), (mutex), __THROWNL)
OPENRAC_WATCH(
    Fault::Lock, int, pthread_mutex_trylock, (pthread_mutex_t * mutex), (mutex), __THROWNL
)
OPENRAC_WATCH(Fault::Lock, int, pthread_rwlock_rdlock, (pthread_rwlock_t * lock), (lock), __THROWNL)
OPENRAC_WATCH(Fault::Lock, int, pthread_rwlock_wrlock, (pthread_rwlock_t * lock), (lock), __THROWNL)
OPENRAC_WATCH(
    Fault::Lock,
    int,
    pthread_cond_wait,
    (pthread_cond_t * condition, pthread_mutex_t* mutex),
    (condition, mutex),
)
OPENRAC_WATCH(Fault::Lock, int, __cxa_guard_acquire, (long long* guard), (guard), )
OPENRAC_WATCH(Fault::System, int, sched_yield, (), (), __THROW)
OPENRAC_WATCH(Fault::System, int, nanosleep, (const timespec* time, timespec* left), (time, left), )
OPENRAC_WATCH(
    Fault::System,
    int,
    clock_nanosleep,
    (clockid_t clock, int flags, const timespec* time, timespec* left),
    (clock, flags, time, left),
)

// ---- Streams and files ----

OPENRAC_WATCH(Fault::File, std::FILE*, fopen, (const char* path, const char* mode), (path, mode), )
OPENRAC_WATCH(Fault::File, int, fflush, (std::FILE * stream), (stream), )
OPENRAC_WATCH(Fault::File, int, fputs, (const char* text, std::FILE* stream), (text, stream), )
OPENRAC_WATCH(
    Fault::File,
    std::size_t,
    fwrite,
    (const void* data, std::size_t size, std::size_t count, std::FILE* stream),
    (data, size, count, stream),
)
OPENRAC_WATCH(
    Fault::File,
    std::size_t,
    fread,
    (void* data, std::size_t size, std::size_t count, std::FILE* stream),
    (data, size, count, stream),
)
OPENRAC_WATCH(
    Fault::File, ssize_t, write, (int file, const void* data, std::size_t size), (file, data, size),
)
OPENRAC_WATCH(
    Fault::File, ssize_t, read, (int file, void* data, std::size_t size), (file, data, size),
)

extern "C" int fprintf(std::FILE* stream, const char* format, ...) {
    note_fault(Fault::File, "fprintf");
    std::va_list arguments;

    va_start(arguments, format);
    const int written = std::vfprintf(stream, format, arguments);
    va_end(arguments);

    return written;
}

// ---- Exceptions ----

// The first thing a throw does, before it takes memory for the exception.
OPENRAC_WATCH(Fault::Throw, void*, __cxa_allocate_exception, (std::size_t size), (size), noexcept)

#endif
