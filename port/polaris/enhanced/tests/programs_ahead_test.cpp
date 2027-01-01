// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Tests that a first run makes the programs of the whole game (programs_ahead.h) with the build's
// own pipeline seed, for the plain and the Enhanced renderer, without a word from Vulkan's
// validation, and that nothing is left to make then.
//
// Each run is a context of its own, on one private pipeline cache file and its manifest
// (OPENRAC_VULKAN_PIPELINE_CACHE, set before anything reads the environment).

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

#include "polaris/backends/vulkan/vk.h"
#include "polaris/backends/vulkan/vk_internal.h"
#include "polaris/core/settings/enhanced_rendering.h"
#include "polaris/core/settings/render_opt.h"
#include "polaris/enhanced/renderer/programs_ahead.h"
#include "polaris/gpu/submit.h"
#include "tests/check.h"
#include "tests/renderer_gl_context.h"

namespace {

namespace fs = std::filesystem;
namespace gpu = openrac::renderer::gpu;
namespace vk = openrac::vk;

// The time of one step, in seconds.
constexpr double kStep = 0.1;
// The samples of the plain renderer's world.
constexpr int kSamples = 4;

// Makes the programs of the whole game in a context of its own, as a load does. Returns the
// pipelines made.
std::uint64_t run(bool enhanced) {
    openrac::test::GlContext context;
    std::string error;

    openrac::renderer::set_enhanced_rendering(enhanced);
    CHECK(context.open(error));
    vk::prewarm_enhanced(enhanced);
    gpu::expect_frame(enhanced ? 0 : kSamples, false);

    CHECK(gpu::wants_programs(enhanced));

    openrac::enhanced::ProgramsAhead programs(enhanced);

    // Each step, until all are linked.
    while (programs.link(kStep) < 1.0f) {
    }

    // The driver's best version is left out, as it only takes longer.
    while (gpu::prepare_draws(kStep, gpu::Prepare::Drawable) < 1.0f) {
    }

    const std::uint64_t made = vk::wait_for_pipeline_prewarm();

    programs.release(true);
    CHECK(!gpu::wants_programs(enhanced));
    CHECK(vk::submission_counters().validation_errors == 0);

    return made;
}

// Whether a Vulkan context opens here.
bool vulkan_opens() {
    openrac::test::GlContext context;
    std::string error;

    return context.open(error) && vk::active();
}

}  // namespace

int main() {
    std::error_code ec;
    const fs::path folder = fs::temp_directory_path() / "openrac_programs_ahead_test";
    const fs::path cache = folder / "pipelines.bin";

    fs::remove_all(folder, ec);
    fs::create_directories(folder, ec);

#if defined(_WIN32)
    _putenv_s("OPENRAC_VULKAN_PIPELINE_CACHE", cache.string().c_str());
#else
    setenv("OPENRAC_VULKAN_PIPELINE_CACHE", cache.c_str(), 1);
#endif

    openrac::renderer::render_opt::set(openrac::renderer::render_opt::Opt::PipelineSeed, true);

    // Nothing to test without Vulkan.
    if (!vulkan_opens()) {
        std::puts("SKIP: Vulkan unavailable");
        fs::remove_all(folder, ec);
        return openrac::test::kSkip;
    }

    // The plain renderer, then the Enhanced one.
    for (const bool enhanced : {false, true}) {
        const std::uint64_t made = run(enhanced);

        std::printf(
            "%s: %llu pipelines\n",
            enhanced ? "enhanced" : "plain",
            static_cast<unsigned long long>(made)
        );
        CHECK(made > 0);
    }

    fs::remove_all(folder, ec);

    return openrac::test::result();
}
