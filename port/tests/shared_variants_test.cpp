// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Tests polaris/backends/vulkan/pipelines/shared_variants.h: which shaders MoltenVK must get from one
// thread at a time, and that two threads never hold one of them together. It needs no GPU.

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "polaris/backends/vulkan/pipelines/shader_compiler.h"
#include "polaris/backends/vulkan/pipelines/shared_variants.h"
#include "tests/check.h"

namespace {

namespace vk = openrac::vk;

// The SPIR-V of a fragment stage that samples `count` textures, `count` as GLSL writes it.
std::vector<std::uint32_t> fragment(const std::string& before, const std::string& count) {
    vk::CompiledProgram program;
    std::string error;

    CHECK(
        vk::compile_program(
            "#version 410 core\nvoid main() { gl_Position = vec4(0.0); }\n",
            "#version 450 core\n" + before
                + "layout(set = 1, binding = 0) uniform sampler2D pictures[" + count
                + "];\nlayout(location = 0) out vec4 result;\n"
                  "void main() { result = texture(pictures[1], vec2(0.5)); }\n",
            program,
            error
        )
    );

    return program.fragment;
}

VkShaderModule handle(std::uintptr_t n) {
    return reinterpret_cast<VkShaderModule>(n);
}

void test_an_array_sized_by_a_constant_is_found() {
    CHECK(
        vk::sizes_array_by_constant(fragment("layout(constant_id = 901) const uint n = 8;\n", "n"))
    );
    CHECK(!vk::sizes_array_by_constant(fragment("", "8")));
    CHECK(!vk::sizes_array_by_constant({}));
}

void test_one_thread_at_a_time() {
    const auto sized = fragment("layout(constant_id = 901) const uint n = 8;\n", "n");
    const auto plain = fragment("", "8");
    vk::SharedVariants variants;

    // Two modules of one code, and one that any thread may use.
    variants.add(handle(1), sized);
    variants.add(handle(2), sized);
    variants.add(handle(3), plain);

    std::atomic<int> inside = 0;
    std::atomic<int> most = 0;
    std::vector<std::thread> threads;

    for (int n = 0; n < 8; ++n) {
        threads.emplace_back([&, n] {
            for (int k = 0; k < 500; ++k) {
                const auto turn = n % 2 == 0 ? variants.hold(handle(3), handle(1 + (k & 1)))
                                             : variants.hold(handle(2), handle(1));

                CHECK(turn[0].owns_lock() && !turn[1].owns_lock());
                most = std::max(most.load(), ++inside);
                --inside;
            }
        });
    }

    for (std::thread& thread : threads) {
        thread.join();
    }

    CHECK(most == 1);
    CHECK(!variants.hold(handle(3), handle(4))[0].owns_lock());

    // A handle used again for another shader is free.
    variants.add(handle(1), plain);
    CHECK(!variants.hold(handle(3), handle(1))[0].owns_lock());
}

}  // namespace

int main() {
    test_an_array_sized_by_a_constant_is_found();
    test_one_thread_at_a_time();

    return openrac::test::result();
}
