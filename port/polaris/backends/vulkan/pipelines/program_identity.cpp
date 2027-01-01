// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The identity of a program (program_identity.h). Knows nothing of a device.

#include "polaris/backends/vulkan/pipelines/program_identity.h"

#include <array>
#include <cstddef>
#include <vector>

namespace openrac::vk::detail {
namespace {

// The finaliser of SplitMix64 (documented: Steele, Lea and Flood's SplitMix), which spreads FNV's
// weak low bits over the whole word before they pick a slot.
constexpr std::uint64_t kMixFirst = 0xBF58476D1CE4E5B9u;
constexpr std::uint64_t kMixSecond = 0x94D049BB133111EBu;
constexpr int kMixShiftFirst = 30;
constexpr int kMixShiftSecond = 27;
constexpr int kMixShiftLast = 31;

// Returns the hash of one stage's SPIR-V words, two to each 64-bit word, and their count.
std::uint64_t stage_hash(const std::vector<std::uint32_t>& words) {
    std::uint64_t hash = kFnvBasis;

    // Each pair of words as one, the odd last one alone.
    for (std::size_t n = 0; n < words.size(); n += 2) {
        const std::uint64_t high = n + 1 < words.size() ? words[n + 1] : 0;

        hash = (hash ^ (words[n] | (high << 32U))) * kFnvPrime;
    }

    return hash ^ words.size();
}

}  // namespace

std::uint64_t hash_words(std::span<const std::uint64_t> words) {
    std::uint64_t hash = kFnvBasis;

    // FNV-1a a word at a time rather than a byte: a key is read once a draw.
    for (const std::uint64_t word : words) {
        hash = (hash ^ word) * kFnvPrime;
    }

    hash = (hash ^ (hash >> kMixShiftFirst)) * kMixFirst;
    hash = (hash ^ (hash >> kMixShiftSecond)) * kMixSecond;

    return hash ^ (hash >> kMixShiftLast);
}

std::uint64_t program_identity(
    const CompiledProgram& program, bool gpu_materials, bool dynamic_uniforms
) {
    const std::uint64_t layout = (gpu_materials ? 1U : 0U) | (dynamic_uniforms ? 2U : 0U);

    // A program has either the first two stages or the last one.
    const std::array<std::uint64_t, 3> parts =
        {stage_hash(program.vertex),
         stage_hash(program.compute.empty() ? program.fragment : program.compute),
         layout};
    const std::uint64_t identity = hash_words(parts);

    // 0 means no identity: a program that hashes to it takes the next value.
    return identity != 0 ? identity : 1;
}

}  // namespace openrac::vk::detail
