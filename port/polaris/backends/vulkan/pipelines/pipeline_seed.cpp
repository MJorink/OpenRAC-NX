// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The pipeline seed's bytes (pipeline_seed.h), from the shader library beside the programs.

#include "polaris/backends/vulkan/pipelines/pipeline_seed.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

// The seed for this build's shaders, made by tools/pipeline_seed (cmake/ShaderCompiler.cmake).
extern "C" const char* openrac_pipeline_seed(std::size_t* size);

namespace openrac::vk {
namespace {

// A test's seed, when one is set.
std::span<const char> g_test_seed;

// Returns the manifest that seed.py packed into `bytes` (its function packed): runs of words, each
// XORed with the word an entry before it.
std::vector<char> unpack_seed(std::span<const char> bytes) {
    const auto word = [bytes](std::size_t n) {
        std::uint32_t value = 0;

        std::memcpy(&value, bytes.data() + n * sizeof value, sizeof value);
        return value;
    };
    const std::size_t end = bytes.size() / sizeof(std::uint32_t);
    // The count of words, and of an entry's.
    constexpr std::size_t kHeader = 2;

    // Not a seed.
    if (end < kHeader) {
        return {};
    }

    const std::size_t stride = word(1);
    std::vector<std::uint32_t> words(word(0));
    std::size_t made = 0;

    // Each run: how many words are as before, how many are not, and those.
    for (std::size_t at = kHeader; at + 1 < end;) {
        made += word(at);
        const std::size_t changed = std::min<std::size_t>(word(at + 1), end - at - 2);

        // More than there should be: damaged.
        if (made + changed > words.size()) {
            return {};
        }

        // Those that are not.
        for (std::size_t n = 0; n < changed; ++n) {
            words[made + n] = word(at + 2 + n);
        }

        made += changed;
        at += 2 + changed;
    }

    // Each word from the one an entry before it.
    for (std::size_t n = stride; n < words.size(); ++n) {
        words[n] ^= words[n - stride];
    }

    std::vector<char> data(words.size() * sizeof(std::uint32_t));

    std::memcpy(data.data(), words.data(), data.size());
    return data;
}

}  // namespace

std::vector<char> pipeline_seed() {
    // A test's seed first.
    if (!g_test_seed.empty()) {
        return {g_test_seed.begin(), g_test_seed.end()};
    }

    std::size_t size = 0;
    const char* data = openrac_pipeline_seed(&size);

    return unpack_seed({data, size});
}

void set_test_pipeline_seed(std::span<const char> bytes) {
    g_test_seed = bytes;
}

}  // namespace openrac::vk
