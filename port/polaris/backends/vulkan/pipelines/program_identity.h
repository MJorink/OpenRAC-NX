// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The identity a program has in the pipeline manifest, the same on every machine and in the build's
// shader compiler, which names the seed's programs by it (tools/pipeline_seed).

#pragma once

#include <cstdint>
#include <span>

#include "polaris/backends/vulkan/pipelines/shader_compiler.h"

namespace openrac::vk::detail {

// FNV-1a's 64-bit offset basis and prime (documented: the FNV hash's specification).
inline constexpr std::uint64_t kFnvBasis = 0xCBF29CE484222325u;

inline constexpr std::uint64_t kFnvPrime = 0x100000001B3u;

// Returns the 64-bit hash of `words`: FNV-1a over them, then mixed, so that its low bits pick a
// slot of a table.
std::uint64_t hash_words(std::span<const std::uint64_t> words);

// Returns the identity of `program`: a hash of its SPIR-V and of what its layout depends on, the
// material pages and the dynamic uniforms. Never 0.
std::uint64_t program_identity(
    const CompiledProgram& program, bool gpu_materials, bool dynamic_uniforms
);

}  // namespace openrac::vk::detail
