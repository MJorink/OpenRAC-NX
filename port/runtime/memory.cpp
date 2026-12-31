// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Game memory. The whole 32-bit address space is reserved so that any game
// address is base + address, with no check and no branch; only the regions
// in guest.h's map are backed by pages. Main RAM is one shared object mapped
// three times (cached, uncached, uncached-accelerated), so a write through
// one alias is read through the others, as on the console.

#include "openrac/memory.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "common/log.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#ifndef __SWITCH__
#include <csignal>
#include <fcntl.h>
#include <unistd.h>

#include <sys/mman.h>
#if defined(OPENRAC_IOS)
#include <mach/mach.h>
#include <mach/vm_map.h>
#endif
#if defined(__ANDROID__)
#include <sys/syscall.h>
#endif
#else
#include <switch.h>
#endif
#endif

extern "C" {
std::uint8_t* openrac_guest_base = nullptr;
std::uint32_t openrac_guest_ram_size = GUEST_RAM_SIZE;
}

namespace openrac::runtime {
namespace {

constexpr std::uint64_t kReservation = 0x100000000ull;  // 4 GB: every gaddr

struct Region {
    gaddr address;
    std::uint32_t size;
    bool saved = true;  // in a snapshot, and cleared with the rest
};

// Everything but main RAM and its aliases, which are mapped separately.
constexpr Region kPlainRegions[] = {
    {GUEST_EE_REGS, GUEST_EE_REGS_SIZE},
    {GUEST_VU_MEM, GUEST_VU_MEM_SIZE},
    {GUEST_GS_REGS, GUEST_GS_REGS_SIZE},
    {GUEST_SCRATCHPAD, GUEST_SCRATCHPAD_SIZE},
    {GUEST_PORT, GUEST_PORT_SIZE},
    {GUEST_PORT_LOW, GUEST_PORT_LOW_SIZE},
    {GUEST_PORT_WORLDS, GUEST_PORT_WORLDS_SIZE, false},
};

constexpr gaddr kRamViews[] = {GUEST_RAM, GUEST_RAM_UNCACHED, GUEST_RAM_UNCACHED_ACCEL};

Memory* g_memory = nullptr;

std::uint32_t page_size() {
#if defined(_WIN32)
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return info.dwAllocationGranularity;  // views and placeholders split at 64 KB
#elif defined(__SWITCH__)
    return 0x1000;
#else
    return static_cast<std::uint32_t>(sysconf(_SC_PAGESIZE));
#endif
}

std::uint32_t round_up(std::uint32_t size, std::uint32_t page) {
    return (size + page - 1) / page * page;
}

}  // namespace

#if defined(_WIN32)

namespace {

// VirtualAlloc2 and MapViewOfFile3 (Windows 10 1803) are looked up at run
// time so the port still starts, without the aliases, on older systems.
using VirtualAlloc2Fn =
    PVOID(WINAPI*)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, MEM_EXTENDED_PARAMETER*, ULONG);
using MapViewOfFile3Fn = PVOID(WINAPI*)(
    HANDLE, HANDLE, PVOID, ULONG64, SIZE_T, ULONG, ULONG, MEM_EXTENDED_PARAMETER*, ULONG
);

bool map_with_placeholders(std::uint8_t** base_out, std::uint32_t ram_size) {
    HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
    if (kernelbase == nullptr) {
        return false;
    }
    auto virtual_alloc2 =
        reinterpret_cast<VirtualAlloc2Fn>(GetProcAddress(kernelbase, "VirtualAlloc2"));
    auto map_view3 =
        reinterpret_cast<MapViewOfFile3Fn>(GetProcAddress(kernelbase, "MapViewOfFile3"));
    if (virtual_alloc2 == nullptr || map_view3 == nullptr) {
        return false;
    }
    auto* base = static_cast<std::uint8_t*>(virtual_alloc2(
        nullptr,
        nullptr,
        kReservation,
        MEM_RESERVE | MEM_RESERVE_PLACEHOLDER,
        PAGE_NOACCESS,
        nullptr,
        0
    ));
    if (base == nullptr) {
        return false;
    }
    const std::uint32_t page = page_size();
    // Split the placeholder so that each region is a placeholder of its own.
    auto carve = [&](gaddr address, std::uint32_t size) {
        return VirtualFree(base + address, size, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER) != 0;
    };
    HANDLE ram =
        CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, ram_size, nullptr);
    if (ram == nullptr) {
        return false;
    }
    for (gaddr view : kRamViews) {
        if (!carve(view, ram_size)
            || map_view3(
                   ram,
                   GetCurrentProcess(),
                   base + view,
                   0,
                   ram_size,
                   MEM_REPLACE_PLACEHOLDER,
                   PAGE_READWRITE,
                   nullptr,
                   0
               ) == nullptr) {
            return false;
        }
    }
    for (const Region& r : kPlainRegions) {
        const std::uint32_t size = round_up(r.size, page);
        if (!carve(r.address, size)
            || virtual_alloc2(
                   GetCurrentProcess(),
                   base + r.address,
                   size,
                   MEM_RESERVE | MEM_COMMIT | MEM_REPLACE_PLACEHOLDER,
                   PAGE_READWRITE,
                   nullptr,
                   0
               ) == nullptr) {
            return false;
        }
    }
    *base_out = base;
    return true;
}

}  // namespace

void Memory::map_all() {
    if (map_with_placeholders(&base_, ram_size_)) {
        aliases_ = true;
        return;
    }
    // Without placeholders: no aliases, every region committed on its own.
    base_ =
        static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kReservation, MEM_RESERVE, PAGE_NOACCESS));
    if (base_ == nullptr) {
        log::fatal("could not reserve 4 GB of address space for game memory");
    }
    const std::uint32_t page = page_size();
    if (VirtualAlloc(base_ + GUEST_RAM, ram_size_, MEM_COMMIT, PAGE_READWRITE) == nullptr) {
        log::fatal("could not commit game RAM");
    }
    for (const Region& r : kPlainRegions) {
        if (VirtualAlloc(base_ + r.address, round_up(r.size, page), MEM_COMMIT, PAGE_READWRITE)
            == nullptr) {
            log::fatalf("could not commit game memory at {:#x}", r.address);
        }
    }
    aliases_ = false;
    log::warn("this Windows has no memory placeholders (before 10 1803): uncached RAM addresses "
              "are not mapped");
}

#else  // POSIX
#ifndef __SWITCH__

namespace {

#if !defined(OPENRAC_IOS)
int ram_object() {
#if defined(__ANDROID__) && __ANDROID_API__ < 30
    // bionic declares memfd_create from API 30; the kernel call is older (Linux 3.17).
    return static_cast<int>(syscall(__NR_memfd_create, "openrac-ram", 0));
#elif defined(__linux__)
    return memfd_create("openrac-ram", 0);
#else
    char name[64];
    std::snprintf(name, sizeof name, "/openrac-ram-%d", static_cast<int>(getpid()));
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd >= 0) {
        shm_unlink(name);
    }
    return fd;
#endif
}

#endif

bool map_fixed(std::uint8_t* at, std::size_t size, int fd) {
    const int flags =
        fd >= 0 ? (MAP_SHARED | MAP_FIXED) : (MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED);
    void* p = mmap(at, size, PROT_READ | PROT_WRITE, flags, fd, 0);
    return p == at;
}

}  // namespace

void Memory::map_all() {
    void* reserved =
        mmap(nullptr, kReservation, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (reserved == MAP_FAILED) {
        log::fatal("could not reserve 4 GB of address space for game memory");
    }
    base_ = static_cast<std::uint8_t*>(reserved);

    aliases_ = false;
#if defined(OPENRAC_IOS)
    // iOS's sandbox has no POSIX shared-memory namespace. Remap the same anonymous pages
    // into the console's cached/uncached views without creating a file or copying its RAM.
    if (!map_fixed(base_ + GUEST_RAM, ram_size_, -1)) {
        log::fatal("could not map game RAM");
    }

    aliases_ = true;

    for (gaddr view : kRamViews) {
        if (view == GUEST_RAM) {
            continue;
        }

        vm_address_t destination = reinterpret_cast<vm_address_t>(base_ + view);
        vm_prot_t current = VM_PROT_NONE;
        vm_prot_t maximum = VM_PROT_NONE;
        const kern_return_t result = vm_remap(
            mach_task_self(),
            &destination,
            ram_size_,
            0,
            VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE,
            mach_task_self(),
            reinterpret_cast<vm_address_t>(base_ + GUEST_RAM),
            false,
            &current,
            &maximum,
            VM_INHERIT_NONE
        );

        if (result != KERN_SUCCESS) {
            log::fatalf("could not alias game RAM: {}", result);
        }
    }
#else
    int fd = ram_object();
    if (fd >= 0 && ftruncate(fd, ram_size_) == 0) {
        aliases_ = true;
        for (gaddr view : kRamViews) {
            if (!map_fixed(base_ + view, ram_size_, fd)) {
                aliases_ = false;
                break;
            }
        }
    }
    if (fd >= 0) {
        close(fd);
    }
    if (!aliases_) {
        if (!map_fixed(base_ + GUEST_RAM, ram_size_, -1)) {
            log::fatal("could not map game RAM");
        }
        log::warn("main RAM could not be aliased: uncached RAM addresses are not mapped");
    }
#endif
    const std::uint32_t page = page_size();
    for (const Region& r : kPlainRegions) {
        if (!map_fixed(base_ + r.address, round_up(r.size, page), -1)) {
            log::fatalf("could not map game memory at {:#x}", r.address);
        }
    }
}

#else  // Nintendo Switch

namespace {

// Heap memory moved to an address of our choice, as the loader does with a program's data: the
// kernel leaves the heap's own addresses without access until it is put back. With the process
// handle the loader gives a homebrew program.
struct Moved {
    std::uint8_t* at = nullptr;
    std::uint8_t* heap = nullptr;
    std::uint64_t size = 0;
};

// The uncached views of main RAM, mapped a second and third time from where it was moved to.
struct View {
    std::uint8_t* at = nullptr;
    std::uint8_t* ram = nullptr;
    std::uint64_t size = 0;
};

std::vector<Moved> g_moved;
std::vector<View> g_views;

void move_heap(std::uint8_t* at, std::uint8_t* heap, std::uint64_t size) {
    const Handle self = envGetOwnProcessHandle();
    const auto to = reinterpret_cast<std::uint64_t>(at);
    Result result =
        svcMapProcessCodeMemory(self, to, reinterpret_cast<std::uint64_t>(heap), size);
    if (R_SUCCEEDED(result)) {
        g_moved.push_back({at, heap, size});
        result = svcSetProcessMemoryPermission(self, to, size, Perm_Rw);
    }
    if (R_FAILED(result)) {
        log::fatalf("could not map {:#x} bytes of game memory (result {:#x})", size, result);
    }
}

}  // namespace

void Memory::map_all() {
    // The kernel maps in blocks of 2 MB where both addresses are aligned to it: fewer TLB misses.
    constexpr std::uint64_t kBlock = 0x200000;
    std::uint64_t total = round_up(ram_size_, kBlock);
    for (const Region& r : kPlainRegions) {
        total += round_up(r.size, r.size >= kBlock ? kBlock : page_size());
    }
    auto* heap = static_cast<std::uint8_t*>(std::aligned_alloc(kBlock, round_up(total, kBlock)));
    if (heap == nullptr) {
        log::fatal("could not allocate game memory (about 64 MB)");
    }
    g_moved.reserve(1 + std::size(kPlainRegions));
    g_views.reserve(std::size(kRamViews));

    virtmemLock();
    void* found = virtmemFindCodeMemory(kReservation + kBlock, 0x1000);
    if (found == nullptr || virtmemAddReservation(found, kReservation + kBlock) == nullptr) {
        virtmemUnlock();
        log::fatal("could not reserve 4 GB of address space for game memory");
    }
    virtmemUnlock();
    base_ = reinterpret_cast<std::uint8_t*>(
        (reinterpret_cast<std::uintptr_t>(found) + kBlock - 1) & ~(kBlock - 1)
    );

    move_heap(base_ + GUEST_RAM, heap, ram_size_);
    std::uint64_t used = round_up(ram_size_, kBlock);
    // The large regions first, so that each starts on a block.
    for (const bool large : {true, false}) {
        for (const Region& r : kPlainRegions) {
            if ((r.size >= kBlock) == large) {
                const std::uint32_t size = round_up(r.size, large ? kBlock : page_size());
                move_heap(base_ + r.address, heap + used, size);
                used += size;
            }
        }
    }
    for (const gaddr view : kRamViews) {
        if (view == GUEST_RAM) {
            continue;
        }
        const Result result = svcMapProcessMemory(
            base_ + view,
            envGetOwnProcessHandle(),
            reinterpret_cast<std::uint64_t>(base_ + GUEST_RAM),
            ram_size_
        );
        if (R_FAILED(result)) {
            log::fatalf("could not alias game RAM (result {:#x})", result);
        }
        g_views.push_back({base_ + view, base_ + GUEST_RAM, ram_size_});
    }
    aliases_ = true;
}
#endif

#endif

Memory& Memory::create(std::uint32_t ram_size) {
    if (ram_size != GUEST_RAM_SIZE && ram_size != GUEST_RAM_EXPANDED_SIZE) {
        log::fatalf("game RAM size {:#x} is outside the supported range", ram_size);
    }
#if defined(OPENRAC_COMPACT_GUEST_MEMORY)
    // The compact backing (openrac/guest.h) holds the console's 32 MiB of RAM only.
    if (ram_size != GUEST_RAM_SIZE) {
        log::fatal("expanded game RAM is not supported with compact game memory");
    }
#endif
    if (g_memory != nullptr) {
        if (g_memory->ram_size_ != ram_size) {
            log::fatal("game memory was already created with a different RAM size");
        }
        return *g_memory;
    }
    g_memory = new Memory();
    g_memory->ram_size_ = ram_size;
    g_memory->map_all();
    openrac_guest_base = g_memory->base_;
    openrac_guest_ram_size = ram_size;
    g_memory->clear();
    return *g_memory;
}

Memory& Memory::get() {
    if (g_memory == nullptr) {
        log::fatal("game memory used before Memory::create");
    }
    return *g_memory;
}

bool Memory::mapped(gaddr address, std::size_t size) const {
    const std::uint64_t begin = address;
    const std::uint64_t end = begin + size;
    auto inside = [&](gaddr at, std::uint32_t length) {
        return begin >= at && end <= static_cast<std::uint64_t>(at) + length;
    };
    if (inside(GUEST_RAM, ram_size_)) {
        return true;
    }
    if (aliases_
        && (inside(GUEST_RAM_UNCACHED, ram_size_) || inside(GUEST_RAM_UNCACHED_ACCEL, ram_size_))) {
        return true;
    }
    for (const Region& r : kPlainRegions) {
        if (inside(r.address, r.size)) {
            return true;
        }
    }
    return false;
}

std::span<std::uint8_t> Memory::bytes(gaddr address, std::size_t size) {
    if (!mapped(address, size)) {
        log::fatalf("game memory {:#010x}+{:#x} is not mapped", address, size);
    }
    return {static_cast<std::uint8_t*>(G(address)), size};
}

void Memory::clear() {
    std::memset(base_ + GUEST_RAM, 0, ram_size_);
    for (const Region& r : kPlainRegions) {
        if (r.saved) {
            std::memset(G(r.address), 0, r.size);
        }
    }
    openrac_guest_sp = GUEST_STACK_TOP;
}

std::size_t Memory::snapshot_size() {
    std::size_t size = openrac_guest_ram_size;
    for (const Region& r : kPlainRegions) {
        size += r.saved ? r.size : 0;
    }
    return size;
}

bool Memory::save_snapshot(std::span<std::uint8_t> out) const {
    if (out.size() != snapshot_size()) {
        return false;
    }
    std::size_t at = 0;
    std::memcpy(out.data() + at, base_ + GUEST_RAM, ram_size_);
    at += ram_size_;
    for (const Region& r : kPlainRegions) {
        if (r.saved) {
            std::memcpy(out.data() + at, G(r.address), r.size);
            at += r.size;
        }
    }
    return true;
}

bool Memory::restore_snapshot(
    std::span<const std::uint8_t> in, const openrac_guest_allocation_state& allocations
) {
    try {
        if (in.size() != snapshot_size()) {
            return false;
        }
        openrac_guest_allocation_state current{};
        openrac_guest_get_allocation_state(&current);
        if (allocations.strings_end < GUEST_STRINGS
            || allocations.strings_end > GUEST_STRINGS + GUEST_STRINGS_SIZE
            || current.strings_end > GUEST_STRINGS + GUEST_STRINGS_SIZE
            || allocations.statics_end < GUEST_STATICS
            || current.statics_end > GUEST_STATICS + GUEST_STATICS_SIZE
            || allocations.statics_end > allocations.static_sites_begin
            || current.statics_end > current.static_sites_begin
            || current.static_sites_begin < GUEST_STATICS
            || current.static_sites_begin > GUEST_STATICS + GUEST_STATICS_SIZE
            || allocations.static_sites_begin > GUEST_STATICS + GUEST_STATICS_SIZE) {
            return false;
        }
        const std::size_t strings_tail_size = allocations.strings_end <= current.strings_end
                                                  ? current.strings_end - allocations.strings_end
                                                  : 0;
        const std::size_t statics_tail_size = allocations.statics_end <= current.statics_end
                                                  ? current.statics_end - allocations.statics_end
                                                  : 0;
        const std::size_t static_sites_tail_size =
            current.static_sites_begin <= allocations.static_sites_begin
                ? allocations.static_sites_begin - current.static_sites_begin
                : 0;
        std::vector<std::uint8_t> strings_tail(strings_tail_size);
        std::vector<std::uint8_t> statics_tail(statics_tail_size);
        std::vector<std::uint8_t> static_sites_tail(static_sites_tail_size);
        if (!strings_tail.empty()) {
            std::memcpy(strings_tail.data(), base_ + allocations.strings_end, strings_tail.size());
        }
        if (!statics_tail.empty()) {
            std::memcpy(statics_tail.data(), base_ + allocations.statics_end, statics_tail.size());
        }
        if (!static_sites_tail.empty()) {
            std::memcpy(
                static_sites_tail.data(),
                base_ + current.static_sites_begin,
                static_sites_tail.size()
            );
        }
        if (allocations.strings_end > current.strings_end) {
            std::memset(
                base_ + current.strings_end, 0, allocations.strings_end - current.strings_end
            );
        }
        if (allocations.statics_end > current.statics_end) {
            std::memset(
                base_ + current.statics_end, 0, allocations.statics_end - current.statics_end
            );
        }
        if (allocations.static_sites_begin < current.static_sites_begin) {
            std::memset(
                base_ + allocations.static_sites_begin,
                0,
                current.static_sites_begin - allocations.static_sites_begin
            );
        }
        std::size_t at = 0;
        std::memcpy(base_ + GUEST_RAM, in.data() + at, ram_size_);
        at += ram_size_;
        for (const Region& r : kPlainRegions) {
            if (r.saved) {
                std::memcpy(G(r.address), in.data() + at, r.size);
                at += r.size;
            }
        }
        if (!strings_tail.empty()) {
            std::memcpy(base_ + allocations.strings_end, strings_tail.data(), strings_tail.size());
        }
        if (!statics_tail.empty()) {
            std::memcpy(base_ + allocations.statics_end, statics_tail.data(), statics_tail.size());
        }
        if (!static_sites_tail.empty()) {
            std::memcpy(
                base_ + current.static_sites_begin,
                static_sites_tail.data(),
                static_sites_tail.size()
            );
        }
        if (allocations.static_sites_begin > current.static_sites_begin) {
            std::memset(
                base_ + current.static_sites_begin,
                0,
                allocations.static_sites_begin - current.static_sites_begin
            );
        }
        return true;
    } catch (const std::bad_alloc&) {
        return false;
    }
}

bool Memory::contains(const void* host, gaddr* address) const {
    auto* p = static_cast<const std::uint8_t*>(host);
    if (p < base_ || p >= base_ + kReservation) {
        return false;
    }
    *address = static_cast<gaddr>(p - base_);
    return true;
}

}  // namespace openrac::runtime

#ifdef __SWITCH__
// libnx calls it last, after the exit handlers and the static destructors. The loader starts the
// next program in this same process, with this heap: it must be whole again.
extern "C" void userAppExit() {
    using namespace openrac::runtime;
    const Handle self = envGetOwnProcessHandle();
    for (const View& v : g_views) {
        svcUnmapProcessMemory(v.at, self, reinterpret_cast<std::uint64_t>(v.ram), v.size);
    }
    for (const Moved& m : g_moved) {
        svcUnmapProcessCodeMemory(
            self,
            reinterpret_cast<std::uint64_t>(m.at),
            reinterpret_cast<std::uint64_t>(m.heap),
            m.size
        );
    }
}
#endif
