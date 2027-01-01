// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The Switch has no Vulkan. The scene and the frontend still name a few of the Vulkan backend's
// functions (polaris/backends/vulkan/vk.h), which answer "not here" when it is not the one that
// draws: these are those answers, without the backend behind them. The renderer's ordered passes
// (gpu::Limits::ordered_passes) are off too, so that no graph is ever run.

#include <memory>
#include <utility>

#include "polaris/backends/vulkan/graph/graph_execution.h"
#include "polaris/backends/vulkan/vk.h"
#include "polaris/core/frame/colour_graph.h"
#include "polaris/core/frame/colour_graph_backend.h"
#include "polaris/core/frame/raster_pass.h"
#include "polaris/core/frame/surface_chain.h"
#include "polaris/core/shader_recipe.h"

namespace openrac::vk {
namespace {

// What a graph's calls give: none is made here.
Unexpected no_vulkan() {
    return unexpected(Error{"there is no Vulkan on the Switch"});
}

}  // namespace

Native native() { return {}; }
bool active() { return false; }
bool copy_to_image(unsigned, void*, std::uint32_t, int, int) { return false; }

ScopedDepthClamp::ScopedDepthClamp() : m_previous(false) {}
ScopedDepthClamp::~ScopedDepthClamp() = default;
BulkTextureUpload::BulkTextureUpload(std::size_t) {}
BulkTextureUpload::~BulkTextureUpload() = default;
void BulkTextureUpload::finish() {}
ScopedDrawSubmissionProfile::ScopedDrawSubmissionProfile(DrawSubmissionProfile&)
    : m_previous(nullptr), m_previous_draw(false) {}
ScopedDrawSubmissionProfile::~ScopedDrawSubmissionProfile() = default;

// ---- Drawing decided on the GPU ----

bool gpu_driven_active() { return false; }
bool gpu_materials_active() { return false; }
std::uint64_t gpu_instance_recording() { return 0; }
bool gpu_register_instances(unsigned, std::span<const renderer::GpuCullBounds>) { return false; }
void gpu_release_instances() {}
GpuDrawCounters gpu_completed_draws() { return {}; }
GpuMaterialCounters gpu_material_counters() { return {}; }
SubmissionCounters submission_counters() { return {}; }
bool draw_gpu_instances(renderer::GpuInstanceBatch, unsigned, unsigned, bool, int) { return false; }
bool draw_short_indexed_instances(unsigned, unsigned, int, int) { return false; }
bool draw_indexed_indirect(unsigned, unsigned) { return false; }

renderer::GpuInstanceBatch gpu_instances(
    unsigned, std::span<const renderer::GpuCullBounds>, const renderer::GpuCullView&
) {
    return {};
}

bool draw_gpu_instance_ranges(
    renderer::GpuInstanceBatch, std::span<const renderer::GpuIndexRange>
) {
    return false;
}

// ---- Targets and the picture ----

bool indexed_viewports_supported(unsigned) { return false; }
void indexed_viewports(std::span<const std::array<int, 4>>) {}
bool resolve_dropping_samples(unsigned, unsigned) { return false; }
void clamp_colour_writes(unsigned) {}
void default_framebuffer_depth(bool) {}
bool hdr_frame() { return false; }
hdr::Output hdr_output() { return hdr::Output::Sdr; }
bool hdr_offered() { return false; }

bool combine_shadow_depth(
    unsigned, unsigned, unsigned, std::array<int, 2>, std::array<int, 4>
) {
    return false;
}

// ---- The device ----

bool tile_based() { return false; }
std::uint32_t vendor_id() { return 0; }
bool split_pass_timing() { return false; }
void keep_programs(bool) {}
bool pipeline_prewarm_busy() { return false; }

// ---- The graph ----

struct GraphExecution::Recording {};

GraphExecution::GraphExecution(std::source_location) {}
GraphExecution::~GraphExecution() = default;

Result<renderer::graph::ImageHandle> GraphExecution::import_attachment(
    std::string_view, unsigned, renderer::graph::Aspect, InitialContents
) {
    return no_vulkan();
}

renderer::graph::Pass GraphExecution::make_pass(std::string_view name) {
    renderer::graph::Pass pass{};

    pass.name = name;
    return pass;
}

void GraphExecution::add_pass(renderer::graph::Pass) {}

Result<void> GraphExecution::add_pass(renderer::graph::Pass, renderer::graph::CommandBuffer) {
    return no_vulkan();
}

Result<renderer::graph::ImageHandle> GraphExecution::import_image(
    std::string_view, unsigned, InitialContents
) {
    return no_vulkan();
}

Result<renderer::graph::BufferHandle> GraphExecution::import_buffer(
    std::string_view, unsigned, InitialContents, BufferVisibility
) {
    return no_vulkan();
}

Result<renderer::graph::BufferUse> GraphExecution::read_buffer(
    std::string_view, unsigned, renderer::graph::Stage, bool
) {
    return no_vulkan();
}

Result<void> GraphExecution::capture_compute_reads(renderer::graph::Pass&, ComputeInputs) {
    return no_vulkan();
}

Result<void> GraphExecution::capture_graphics_reads(renderer::graph::Pass&) { return no_vulkan(); }

Result<void> GraphExecution::run(
    const std::function<void(unsigned)>&, std::optional<renderer::graph::PlanCache::Imports>
) {
    return no_vulkan();
}

Result<void> GraphExecution::run_prepared(const std::function<void()>&) { return no_vulkan(); }

}  // namespace openrac::vk

namespace openrac::renderer {

// ---- The passes' Vulkan side ----
//
// core/frame asks for these only with gpu::Limits::ordered_passes, and runs its passes directly
// without.

namespace backend {
namespace {

Unexpected no_vulkan() {
    return unexpected(Error{"there is no Vulkan on the Switch"});
}

}  // namespace

Result<void> record_colour(
    std::string_view,
    const RenderTarget&,
    const std::function<void()>&,
    ColourAttachments,
    ColourInputs
) {
    return no_vulkan();
}

Result<void> prepare_colour_reads(std::string_view) { return no_vulkan(); }
Result<void> prepare_raster_reads(std::string_view, RasterInputs) { return no_vulkan(); }
bool raster_geometry_filled(const RasterInputs&) { return false; }

Result<void> record_surface_prepass(unsigned, bool, bool, const std::function<void()>&) {
    return no_vulkan();
}

Result<void> record_colour_snapshot(
    unsigned, unsigned, int, const std::function<void(bool)>&, SnapshotAttachments
) {
    return no_vulkan();
}

SurfaceDepthScratch lease_surface_depth(unsigned, std::array<int, 2>) { return {}; }

SurfaceRefractionScratch lease_surface_refraction(unsigned, std::array<int, 2>, bool) {
    return {};
}

bool collecting_surface_chain() { return false; }

Result<void> run_surface_chain(const std::function<void()>&, std::source_location) {
    return no_vulkan();
}

Result<void> run_surface_setup(const std::function<void()>&) { return no_vulkan(); }

Result<bool> queue_surface_copy(unsigned, unsigned, std::array<int, 2>, SurfaceCopy) {
    return no_vulkan();
}

}  // namespace backend

// The lists of programs to make ahead of the first level (polaris/enhanced/renderer/programs_ahead.h)
// are the shader compiler's, and need it. Here the programs are made already (the pack): dkgl reads
// one from it as it is first drawn with.
void renderer_shader_recipes(ShaderRecipes&, bool) {}
void scene_shader_recipes(ShaderRecipes&, bool) {}
void enhanced_shader_recipes(ShaderRecipes&) {}
void fsr_shader_recipes(ShaderRecipes&) {}

}  // namespace openrac::renderer
