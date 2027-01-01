// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Keeps two threads from making a pipeline of the same shader at once, where the driver cannot take
// it. MoltenVK 1.4 compiles a shader whose array is sized by a specialisation constant once for each
// value, and keeps those copies in a std::map of the shader's own that nothing guards
// (MVKShaderLibrary::getMTLFunction), though Vulkan lets pipelines be made on any thread. The
// pre-warm workers and the thread that draws broke that map, which came out as a crash when the
// pipeline cache was destroyed at close.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <volk.h>

namespace openrac::vk {

// Whether the SPIR-V module `code` has an array sized by a specialisation constant.
inline bool sizes_array_by_constant(std::span<const std::uint32_t> code) {
    constexpr unsigned kTypeArray = 28;       // Result, element, length.
    constexpr unsigned kSpecConstant = 50;    // Type, result, value.
    constexpr unsigned kSpecConstantOp = 52;  // Type, result, what it is worked out from.
    std::unordered_set<std::uint32_t> constants;

    // Each instruction after the header of 5 words starts with its own length in words.
    for (std::size_t at = 5; at < code.size();) {
        const unsigned count = code[at] >> 16;
        const unsigned op = code[at] & 0xFFFFu;

        // A length of nothing, or past the end: not a module.
        if (count == 0 || at + count > code.size()) {
            return false;
        }

        // A constant comes before the types that use it.
        if ((op == kSpecConstant || op == kSpecConstantOp) && count > 2) {
            constants.insert(code[at + 2]);
        } else if (op == kTypeArray && count == 4 && constants.contains(code[at + 3])) {
            return true;
        }

        at += count;
    }

    return false;
}

// The shader modules whose pipelines are made one at a time. Any thread may call it.
class SharedVariants {
public:
    using Hold = std::array<std::unique_lock<std::mutex>, 2>;

    // Notes `module`, just made from `code`. The driver knows a shader by its code, so two modules of
    // the same code share a turn.
    void add(VkShaderModule module, std::span<const std::uint32_t> code) {
        constexpr std::uint64_t kPrime = 0x100000001B3u;
        const std::lock_guard guard(m_mutex);

        // A new module may have an old one's handle.
        if (!sizes_array_by_constant(code)) {
            m_turns.erase(module);
            return;
        }

        std::uint64_t hash = 0xCBF29CE484222325u;

        for (const std::uint32_t word : code) {
            hash = (hash ^ word) * kPrime;
        }

        m_turns[module] = static_cast<std::size_t>(hash >> 32) % m_locks.size();
    }

    // Waits until no other thread makes a pipeline of `vertex` or `fragment`, and keeps others from it
    // while the result lives. Free for a module never noted.
    [[nodiscard]] Hold hold(VkShaderModule vertex, VkShaderModule fragment) {
        constexpr std::size_t kFree = ~std::size_t{0};
        std::size_t first = kFree;
        std::size_t second = kFree;

        {
            const std::lock_guard guard(m_mutex);
            const auto turn_of = [this](VkShaderModule module) {
                const auto at = m_turns.find(module);

                return at != m_turns.end() ? at->second : kFree;
            };

            first = turn_of(vertex);
            second = turn_of(fragment);
        }

        // Always the lower first, so that two threads never wait for each other.
        if (second < first) {
            std::swap(first, second);
        }

        Hold held;

        if (first != kFree) {
            held[0] = std::unique_lock(m_locks[first]);
        }

        if (second != kFree && second != first) {
            held[1] = std::unique_lock(m_locks[second]);
        }

        return held;
    }

private:
    std::mutex m_mutex;                                       // Guards m_turns.
    std::unordered_map<VkShaderModule, std::size_t> m_turns;  // Which of m_locks a module takes.
    std::array<std::mutex, 64> m_locks;
};

}  // namespace openrac::vk
