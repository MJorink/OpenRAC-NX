// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Enumerates production recipes, compiles unique variants and records one build's work.
#pragma once
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "polaris/core/shader_recipe.h"
#include "tools/shader_compiler/build_report.h"
#include "tools/shader_compiler/package_output.h"

namespace openrac::shader_compiler {
// Owns one build's source assemblies, deduplicated compilation results and publication report.
class Compiler {
public:
    // Keeps the output directory and its compilation cache for a synchronous invocation.
    explicit Compiler(std::filesystem::path output);
    // Also writes each graphics program as OpenGL and the Switch's deko3d build link it (FP32,
    // clip distances) into `directory`: <key>.vert, <key>.frag and <key>.prog (the encoded
    // program), the input of port/tools/deko3d/dk_pack.py. The key is dkgl's (polaris/backends/dkgl/dkgl.h).
    // `variants` (polaris/backends/dkgl/mode_variants.txt; none if empty) names the feature-mode values made
    // as exact programs; throws if it cannot be read or has a malformed line.
    void dump_gl_programs(std::filesystem::path directory, const std::filesystem::path& variants);
    // Generates and publishes the package; errors leave partial counts for summary().
    void run();
    // Returns the current report, including partial work when compilation failed.
    [[nodiscard]] std::string summary(bool success, std::string_view error = {}) const;

private:
    // Source choices whose combinations must be packaged before a device is known.
    struct Precision {
        bool half;  // FP16 arithmetic capability and preference.
        bool clip;  // Native vertex clip-distance output support.
    };

    // Owns the stages while source transforms build further variants.
    struct ProgramSources {
        std::string vertex;    // Graphics vertex text, empty for compute.
        std::string fragment;  // Graphics fragment text, empty for compute.
        std::string compute;   // Compute text, empty for graphics.
    };

    // One unique program, compiled or read from the cache by the first worker that asks.
    struct Built {
        vk::ShaderKey key;        // Package identity of the final source.
        std::vector<char> raw;    // Encoded program, decoded again by later requests.
        std::vector<char> bytes;  // Compressed package entry.
        bool cache_hit = false;   // Read from the build cache instead of compiled.
    };

    // What one recipe asked for, in order; replayed serially so the package and report match a
    // one-thread run whatever order the workers finished in.
    struct Request {
        enum class Type {
            Stage,
            Program,
            Native
        } type;
        vk::ShaderKey key;                   // Package key of the stage marker or program.
        std::shared_ptr<const Built> built;  // Program result; empty for stage markers.
        std::string name;                    // Manifest name with its variant label.
        ProgramKind kind = ProgramKind::Graphics;
        std::vector<vk::ShaderKey> aliases;  // Vertex fallback, kept only by a first request.
        std::vector<vk::ShaderKey> stages;   // Stage markers, kept only by a first request.
    };

    // One recipe's requests and the labels its names carry.
    struct Job {
        std::string programs;           // Its lines of programs.tsv.
        std::string variant;            // Capability label for build diagnostics.
        std::vector<Request> requests;  // In the order a one-thread run would make them.
    };

    // Collects all enabled source families without windowing or a graphics context.
    void generate();
    // Attributes recipe requests and elapsed work to one source family.
    void family(
        const std::string& name,
        bool enhanced,
        const std::function<void(renderer::ShaderRecipes&)>& collect
    );
    // Returns the shared result for key, building it once across all workers; a compile error
    // carries the name of the request that sees it.
    std::shared_ptr<const Built> build_once(
        vk::ShaderKey key, const std::string& name, const std::function<Built()>& build
    );
    // Reads a cached program, remembering the entry as still in use.
    std::vector<char> read_cache(vk::ShaderKey key);
    // Deletes cache entries this run did not use, so the cache does not grow without end.
    void prune_cache() const;
    // Applies one recipe's requests to the package and the report.
    void replay(const std::string& family, const Job& job);
    // Rejects hash collisions before accepting an earlier compilation result.
    bool contains(vk::ShaderKey key) const;
    // Adds a shared vertex-layout alias without recompressing the existing result.
    void keep_vertex(vk::ShaderKey key, const CompiledVariant& compiled);
    // Records validation of an unmodified source stage for OpenGL-style compile-status queries.
    void keep_stage(vk::ShaderKey key);
    // Requests a stage marker for OpenGL-style compile-status queries.
    static void stage(Job& job, std::string_view kind, const std::string& source);
    // Compiles or restores one complete program and retains its reflection with its bytecode.
    // `gl_linked`: the program exactly as OpenGL links it (no Vulkan-only transform), which
    // dump_gl_programs writes.
    vk::CompiledProgram program(
        Job& job,
        std::string_view name,
        ProgramSources sources,
        Precision precision,
        bool gl_linked = false
    );
    // Writes a program for dump_gl_programs under dkgl's key of `vertex` and `fragment`, once.
    void write_gl_program(
        const std::string& vertex, const std::string& fragment, std::span<const char> program
    );
    // For dump_gl_programs: the programs of a shader with feature modes: the modes as uniforms, as
    // the source has them, and for some sets of values each mode a constant
    // as OpenGL's backend writes it (polaris/backends/opengl/executables.cpp, with_modes).
    void gl_modes(std::string_view name, const std::string& vertex, const std::string& fragment);
    // Lists a program the game links, with its identity and its feature modes, in programs.tsv.
    static void list_program(
        Job& job,
        std::string_view name,
        const vk::CompiledProgram& compiled,
        const std::vector<std::string>& modes,
        bool materials
    );
    // Compiles explicit native Vulkan bindings using the pinned embedded SDK includes.
    void native(Job& job, const renderer::ShaderRecipe& recipe);
    // Enumerates feature modes, colour clamps, material buffers and draw-uniform variants.
    void graphics(
        Job& job,
        std::string_view name,
        ProgramSources sources,
        Precision precision,
        bool materials,
        bool clamp = true
    );
    // Enumerates the concrete programs for one arithmetic and clip-distance configuration.
    void precision_recipe(
        Job& job, std::string_view name, const ProgramSources& sources, Precision precision
    );
    // Applies the shared preamble before enumerating supported precision/capability combinations.
    void recipe(Job& job, const renderer::ShaderRecipe& recipe, bool enhanced);

    std::filesystem::path m_output;  // Generated output and cache directory.
    std::string m_programs;          // The lines of programs.tsv, in recipe order.
    CompiledVariants m_results;      // Owned compressed results in key order.
    std::unordered_map<std::string, std::string> m_includes;  // Owned embedded native SDK headers.
    BuildReport m_report;                                     // Invocation timing and counts.
    std::mutex m_mutex;  // Guards m_built and m_cache_used across workers.
    std::unordered_map<std::uint64_t, std::shared_future<std::shared_ptr<const Built>>> m_built;
    std::set<std::string> m_cache_used;  // Cache file names this run read or wrote.
    std::filesystem::path m_gl_dump;      // dump_gl_programs' directory; empty: none.
    std::set<std::uint64_t> m_gl_dumped;  // dkgl keys written there; guarded by m_mutex.
    std::vector<std::vector<std::pair<std::string, int>>> m_gl_variants;  // dump_gl_programs' sets.
};
}  // namespace openrac::shader_compiler
