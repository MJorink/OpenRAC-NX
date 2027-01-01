// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The guard on Windows (realtime_guard.h). A program reaches a DLL's function through a table of
// addresses in its own memory, the import table. Before main, each address there is replaced by
// that of a small piece of code made here, which notes the call and goes on to the function:
// whatever the function is, since all registers that carry arguments are put back.

#if defined(_WIN32) && defined(_M_X64)

#include <windows.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

#include "tests/taunter/realtime_guard.h"

namespace openrac::test {
namespace {

// The functions a mixer may call: they copy memory, count, or read the time, which the plan allows.
constexpr std::array<std::string_view, 35> kHarmless{
    "memcpy",
    "memmove",
    "memset",
    "memcmp",
    "memchr",
    "strlen",
    "sin",
    "cos",
    "exp",
    "exp2",
    "log",
    "log2",
    "log10",
    "pow",
    "sqrt",
    "floor",
    "ceil",
    "round",
    "lround",
    "fmod",
    "sinf",
    "asinf",
    "atan2f",
    "cosf",
    "expf",
    "exp2f",
    "logf",
    "powf",
    "sqrtf",
    "floorf",
    "ceilf",
    "roundf",
    "lroundf",
    "_Query_perf_counter",
    "_Query_perf_frequency",
};

// How the names of a kind of function begin; the first that fits counts.
struct Kind {
    std::string_view begins;  // The name's beginning.
    Fault fault;              // What a call of it is.
};

// The C library's heap, the C++ library's and the system's locks, streams and files. The rest is
// System.
constexpr std::array<Kind, 25> kKinds{{
    {"__std_atomic_notify", Fault::Wake},
    {"malloc", Fault::Heap},
    {"calloc", Fault::Heap},
    {"realloc", Fault::Heap},
    {"free", Fault::Heap},
    {"_aligned_", Fault::Heap},
    {"Heap", Fault::Heap},
    {"_Mtx_", Fault::Lock},
    {"_Cnd_", Fault::Lock},
    {"??0_Lockit", Fault::Lock},
    {"AcquireSRW", Fault::Lock},
    {"EnterCritical", Fault::Lock},
    {"SleepCondition", Fault::Lock},
    {"WaitFor", Fault::Lock},
    {"__stdio", Fault::File},
    {"__acrt_iob", Fault::File},
    {"f", Fault::File},
    {"_write", Fault::File},
    {"_read", Fault::File},
    {"_open", Fault::File},
    {"_sopen", Fault::File},
    {"CreateFile", Fault::File},
    {"WriteFile", Fault::File},
    {"?_Fiopen", Fault::File},
    {"_CxxThrow", Fault::Throw},
}};

// A function the program takes from a DLL.
struct Import {
    const char* name;  // In the import table, which stays.
    Fault fault;       // What a call of it is.
};

// Called by the pieces of code, before the function of `import`.
void note_import(const Import* import) noexcept {
    note_fault(import->fault, import->name);
}

// The piece of code before a function, with places for three addresses.
constexpr std::array<std::uint8_t, 112> kCode{
    // push rcx, rdx, r8, r9, rax; sub rsp, 60h: aligned again, with room for what follows.
    0x51,
    0x52,
    0x41,
    0x50,
    0x41,
    0x51,
    0x50,
    0x48,
    0x83,
    0xEC,
    0x60,
    // movups [rsp+20h...50h], xmm0...xmm3
    0x0F,
    0x11,
    0x44,
    0x24,
    0x20,
    0x0F,
    0x11,
    0x4C,
    0x24,
    0x30,
    0x0F,
    0x11,
    0x54,
    0x24,
    0x40,
    0x0F,
    0x11,
    0x5C,
    0x24,
    0x50,
    // mov rcx, import (at 33); mov rax, note_import (at 43); call rax
    0x48,
    0xB9,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0x48,
    0xB8,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0xFF,
    0xD0,
    // movups xmm0...xmm3, [rsp+20h...50h]
    0x0F,
    0x10,
    0x44,
    0x24,
    0x20,
    0x0F,
    0x10,
    0x4C,
    0x24,
    0x30,
    0x0F,
    0x10,
    0x54,
    0x24,
    0x40,
    0x0F,
    0x10,
    0x5C,
    0x24,
    0x50,
    // add rsp, 60h; pop rax, r9, r8, rdx, rcx
    0x48,
    0x83,
    0xC4,
    0x60,
    0x58,
    0x41,
    0x59,
    0x41,
    0x58,
    0x5A,
    0x59,
    // mov r11, the function (at 86); jmp r11
    0x49,
    0xBB,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0,
    0x41,
    0xFF,
    0xE3,
};
// Where the addresses go.
constexpr std::size_t kImportAt = 33;
constexpr std::size_t kNoteAt = 43;
constexpr std::size_t kFunctionAt = 86;

// Returns what a call of `name` is.
Fault fault_of(std::string_view name) {
    // The first beginning that fits.
    for (const Kind& kind : kKinds) {
        if (name.starts_with(kind.begins)) {
            return kind.fault;
        }
    }

    return Fault::System;
}

// Returns whether `address` is code: a library's data is in the import table too.
bool is_code(ULONG_PTR address) {
    MEMORY_BASIC_INFORMATION info{};

    return VirtualQuery(reinterpret_cast<const void*>(address), &info, sizeof info) != 0
           && (info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE)) != 0;
}

// Puts a piece of code before each function in the import table.
class Imports {
public:
    Imports() {
        auto* const base = reinterpret_cast<std::uint8_t*>(GetModuleHandleW(nullptr));
        const auto* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* const headers =
            reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        const auto* dll = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(
            base
            + headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress
        );

        m_code = static_cast<std::uint8_t*>(VirtualAlloc(
            nullptr, kMost * kCode.size(), MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE
        ));

        // Each DLL, up to an empty entry.
        for (; m_code != nullptr && dll->Name != 0; ++dll) {
            const auto* names =
                reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + dll->OriginalFirstThunk);
            auto* addresses = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + dll->FirstThunk);

            // Each of its functions.
            for (; names->u1.AddressOfData != 0; ++names, ++addresses) {
                // One taken by its number has no name to go by; the port has none.
                if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) {
                    continue;
                }

                const auto* const by_name =
                    reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);

                watch(static_cast<const char*>(by_name->Name), addresses->u1.Function);
            }
        }
    }

private:
    // More than a test program takes from DLLs.
    static constexpr std::size_t kMost = 1024;

    // Puts a piece of code before the function `name`, whose place in the table is `address`.
    void watch(const char* name, ULONGLONG& address) {
        // A harmless one, data, or one too many.
        if (std::ranges::find(kHarmless, std::string_view(name)) != kHarmless.end()
            || !is_code(address) || m_count == kMost) {
            return;
        }

        Import& import = m_imports[m_count];
        std::uint8_t* const code = m_code + m_count * kCode.size();
        const Import* const which = &import;
        void (*const note)(const Import*) noexcept = &note_import;
        DWORD before = 0;

        import = {name, fault_of(name)};
        std::memcpy(code, kCode.data(), kCode.size());
        std::memcpy(code + kImportAt, &which, sizeof which);
        std::memcpy(code + kNoteAt, &note, sizeof note);
        std::memcpy(code + kFunctionAt, &address, sizeof address);

        // The table is read-only once the program is loaded.
        VirtualProtect(&address, sizeof address, PAGE_READWRITE, &before);
        address = reinterpret_cast<ULONGLONG>(code);
        VirtualProtect(&address, sizeof address, before, &before);
        ++m_count;
    }

    std::uint8_t* m_code = nullptr;         // The pieces of code; the program's until it ends.
    std::array<Import, kMost> m_imports{};  // What each is for.
    std::size_t m_count = 0;                // How many there are.
};

// The test program's, made before main.
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): it watches the whole program
Imports g_imports;

}  // namespace
}  // namespace openrac::test

#endif
