// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How runtime/memory.cpp maps the game's memory on the Switch. Included there, inside namespace
// openrac::runtime, in place of the other systems' ways.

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
    std::uint64_t total = round_up(m_ram_size, kBlock);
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
    m_base = reinterpret_cast<std::uint8_t*>(
        (reinterpret_cast<std::uintptr_t>(found) + kBlock - 1) & ~(kBlock - 1)
    );

    move_heap(m_base + GUEST_RAM, heap, m_ram_size);
    std::uint64_t used = round_up(m_ram_size, kBlock);
    // The large regions first, so that each starts on a block.
    for (const bool large : {true, false}) {
        for (const Region& r : kPlainRegions) {
            if ((r.size >= kBlock) == large) {
                const std::uint32_t size = round_up(r.size, large ? kBlock : page_size());
                move_heap(m_base + r.address, heap + used, size);
                used += size;
            }
        }
    }
    for (const gaddr view : kRamViews) {
        if (view == GUEST_RAM) {
            continue;
        }
        const Result result = svcMapProcessMemory(
            m_base + view,
            envGetOwnProcessHandle(),
            reinterpret_cast<std::uint64_t>(m_base + GUEST_RAM),
            m_ram_size
        );
        if (R_FAILED(result)) {
            log::fatalf("could not alias game RAM (result {:#x})", result);
        }
        g_views.push_back({m_base + view, m_base + GUEST_RAM, m_ram_size});
    }
    m_aliases = true;
}

}  // namespace openrac::runtime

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

namespace openrac::runtime {
