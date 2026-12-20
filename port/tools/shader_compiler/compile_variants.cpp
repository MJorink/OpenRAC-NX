// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Compiles and caches unique programs while retaining their package entries and vertex aliases.
#include <algorithm>
#include <format>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "renderer/dkgl/mode_template.h"
#include "renderer/gl/shader_modes.h"
#include "renderer/gl/shader_precision.h"
#include "renderer/vulkan/pipelines/shader_backend.h"
#include "tools/shader_compiler/compiler.h"
#include "tools/shader_compiler/file_io.h"

namespace openrac::shader_compiler {
using namespace vkgl;

namespace {
// A glslang error; each request adds its own name, as a one-thread run would.
struct CompileError : std::runtime_error {
    using std::runtime_error::runtime_error;
};
}  // namespace

bool Compiler::contains(ShaderKey key) const {
    const auto found = m_results.find(key.key);

    if (found == m_results.end()) {
        return false;
    }

    if (found->second.key != key) {
        throw std::runtime_error("shader package key collision");
    }

    return true;
}

std::shared_ptr<const Compiler::Built> Compiler::build_once(
    ShaderKey key, const std::string& name, const std::function<Built()>& build
) {
    std::promise<std::shared_ptr<const Built>> promise;
    std::shared_future<std::shared_ptr<const Built>> result;
    bool first = false;
    {
        const std::lock_guard lock(m_mutex);
        auto [found, inserted] = m_built.try_emplace(key.key);

        if (inserted) {
            found->second = promise.get_future().share();
            first = true;
        }

        result = found->second;
    }

    if (first) {
        try {
            promise.set_value(std::make_shared<const Built>(build()));
        } catch (...) {
            promise.set_exception(std::current_exception());
        }
    }

    std::shared_ptr<const Built> built;

    try {
        built = result.get();
    } catch (const CompileError& error) {
        throw std::runtime_error(name + ": " + error.what());
    }

    if (built->key != key) {
        throw std::runtime_error("shader package key collision");
    }

    return built;
}

std::vector<char> Compiler::read_cache(ShaderKey key) {
    {
        const std::lock_guard lock(m_mutex);
        m_cache_used.insert(cache_name(key));
    }
    return read_cached_program(m_output, key);
}

void Compiler::prune_cache() const {
    std::error_code error;
    std::vector<std::filesystem::path> unused;
    std::filesystem::directory_iterator entry(m_output / ".cache", error);

    for (; !error && entry != std::filesystem::directory_iterator(); entry.increment(error)) {
        if (!m_cache_used.contains(entry->path().filename().string())) {
            unused.push_back(entry->path());
        }
    }

    for (const auto& path : unused) {
        std::filesystem::remove(path, error);
    }
}

void Compiler::stage(Job& job, std::string_view kind, const std::string& source) {
    if (!source.empty()) {
        job.requests.push_back(
            {Request::Type::Stage, shader_key(kind, {source}), {}, {}, {}, {}, {}}
        );
    }
}

void Compiler::keep_stage(ShaderKey key) {
    if (!contains(key)) {
        const char valid = 1;
        m_results.emplace(key.key, CompiledVariant{key, {}, compress_shader_blob({&valid, 1}), 1});
        ++m_report.stage_records;
    }
}

CompiledProgram Compiler::program(
    Job& job, std::string_view name, ProgramSources sources, Precision precision, bool gl_linked
) {
    auto& [vertex, fragment, compute] = sources;
    const auto [half, clip] = precision;
    vertex = compiler_detail::vertex_clip_distance(
        renderer::shader_precision_source(vertex, half), clip
    );
    fragment = renderer::shader_precision_source(fragment, half);
    compute = renderer::shader_precision_source(compute, half);
    const auto key = shader_key("program", {vertex, fragment, compute});
    const auto label = std::string(name) + " / " + job.variant;
    const auto built = build_once(key, label, [&] {
        CompiledProgram compiled;
        std::string error;
        const auto cache_key =
            shader_key("program", {vertex, fragment, compute}, compiler_detail::compiler_version());
        const bool cache_hit = decode_program(read_cache(cache_key), compiled);

        if (!cache_hit
            && !compiler_detail::compile_program_fresh(
                vertex, fragment, compiled, error, compute
            )) {
            throw CompileError(error);
        }

        auto bytes = encode_program(compiled);

        if (!cache_hit) {
            cache_program(m_output, cache_key, bytes);
        }

        auto packed = compress_shader_blob(bytes);
        return Built{key, std::move(bytes), std::move(packed), cache_hit};
    });

    // The program as OpenGL links it, for the Switch's deko3d shader pack.
    if (gl_linked && !m_gl_dump.empty() && !half && clip) {
        write_gl_program(vertex, fragment, built->raw);
    }

    Request request{
        Request::Type::Program,
        key,
        built,
        label,
        compute.empty() ? ProgramKind::Graphics : ProgramKind::Compute,
        {},
        {}
    };

    // Alias references share the already-compressed program rather than compiling another vertex.
    if (compute.empty()) {
        request.aliases.push_back(shader_key("error vertex", {vertex}));
    }

    for (const auto& [kind, source] :
         {std::pair{"vertex stage", &vertex},
          {"fragment stage", &fragment},
          {"compute stage", &compute}}) {
        if (!source->empty()) {
            request.stages.push_back(shader_key(kind, {*source}));
        }
    }

    job.requests.push_back(std::move(request));
    CompiledProgram compiled;

    if (!decode_program(built->raw, compiled)) {
        throw std::runtime_error("invalid generated program");
    }

    return compiled;
}

void Compiler::native(Job& job, const renderer::ShaderRecipe& recipe) {
    const auto key = shader_key("native", {recipe.compute, recipe.definitions});
    const auto built = build_once(key, recipe.name, [&] {
        NativeComputeShader compiled;
        std::string error;
        const auto include = [&](std::string_view name) -> std::string_view {
            const auto found = m_includes.find(std::string(name));
            return found == m_includes.end() ? std::string_view{} : found->second;
        };
        const auto cache_key = shader_key(
            "native", {recipe.compute, recipe.definitions}, compiler_detail::compiler_version()
        );
        const bool cache_hit = decode_native_shader(read_cache(cache_key), compiled);

        if (!cache_hit
            && !compiler_detail::compile_native_fresh(
                recipe.compute, recipe.definitions, include, compiled, error
            )) {
            throw CompileError(error);
        }

        auto bytes = encode_native_shader(compiled);

        if (!cache_hit) {
            cache_program(m_output, cache_key, bytes);
        }

        auto packed = compress_shader_blob(bytes);
        return Built{key, std::move(bytes), std::move(packed), cache_hit};
    });
    job.requests.push_back(
        {Request::Type::Native, key, built, recipe.name, ProgramKind::NativeCompute, {}, {}}
    );
}

void Compiler::replay(const std::string& family, const Job& job) {
    for (const auto& request : job.requests) {
        if (request.type == Request::Type::Stage) {
            keep_stage(request.key);
            continue;
        }

        if (contains(request.key)) {
            ++m_report.families[family].reused_requests;
            continue;
        }

        const auto& built = *request.built;
        m_results.emplace(
            request.key.key,
            CompiledVariant{request.key, request.name, built.bytes, built.raw.size()}
        );
        m_report.program(family, request.kind, built.cache_hit);

        for (const auto& alias : request.aliases) {
            keep_vertex(alias, m_results.at(request.key.key));
        }

        for (const auto& stage : request.stages) {
            keep_stage(stage);
        }
    }
}

// Keeps one complete vertex interface for substitution when a graphics variant is absent.
void Compiler::keep_vertex(ShaderKey key, const CompiledVariant& compiled) {
    if (contains(key)) {
        return;
    }

    m_results.emplace(key.key, CompiledVariant{key, {}, compiled.bytes, compiled.raw_size});
    ++m_report.vertex_fallback_records;
}

}  // namespace openrac::shader_compiler

namespace openrac::shader_compiler {

void Compiler::write_gl_program(
    const std::string& vertex, const std::string& fragment, std::span<const char> program
) {
    // dkgl's key: FNV-1a 64 over "vertex\0fragment\0" of the sources glShaderSource was given.
    std::uint64_t key = 0xcbf29ce484222325ull;
    for (const std::string* text : {&vertex, &fragment}) {
        for (const char c : *text) {
            key = (key ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
        }
        key *= 0x100000001b3ull;  // the '\0' after each source: (h ^ 0) * prime
    }
    {
        const std::lock_guard lock(m_mutex);
        if (!m_gl_dumped.insert(key).second) {
            return;
        }
    }
    const auto base = (m_gl_dump / std::format("{:016x}", key)).string();
    write_file(base + ".vert", vertex);
    write_file(base + ".frag", fragment);
    write_file(base + ".prog", program);
}

void Compiler::gl_generic(
    std::string_view name, const std::string& vertex, const std::string& fragment
) {
    // OpenGL's stage sources (renderer/gl/shader.cpp, stage_source: FP32, clip distances kept).
    const std::string vs = compiler_detail::vertex_clip_distance(
        renderer::shader_precision_source(vertex, false), true
    );
    const std::string fs = renderer::shader_precision_source(fragment, false);
    // Its feature modes (renderer/gl/shader.cpp, feature_modes).
    std::vector<std::string> modes;
    renderer::shader_modes::append_names(vs, modes);
    renderer::shader_modes::append_names(fs, modes);
    std::erase_if(modes, [&](const std::string& mode) {
        return renderer::shader_modes::declaration(vs, mode).first == std::string::npos
               && renderer::shader_modes::declaration(fs, mode).first == std::string::npos;
    });
    if (modes.empty()) {
        return;
    }
    // One set of values as OpenGL links it (renderer/gl/shader_variants.cpp, specialise).
    const auto specialise = [&](std::string source, const std::vector<int>& values) {
        for (std::size_t n = 0; n < modes.size(); ++n) {
            const auto [from, to] = renderer::shader_modes::declaration(source, modes[n]);
            if (from != std::string::npos) {
                source.replace(
                    from,
                    to - from,
                    std::format(
                        "const int {} = int(0x{:08x}u);", modes[n], static_cast<std::uint32_t>(values[n])
                    )
                );
            }
        }
        return source;
    };
    const auto compile = [&](const std::string& v, const std::string& f, std::string_view what) {
        CompiledProgram compiled;
        std::string error;
        if (!compiler_detail::compile_program_fresh(v, f, compiled, error)) {
            throw std::runtime_error(std::format("{} (deko3d, {}): {}", name, what, error));
        }
        return encode_program(compiled);
    };
    const std::vector<int> zero(modes.size(), 0);
    const std::string zero_vs = specialise(vs, zero), zero_fs = specialise(fs, zero);
    // The generic program: the modes left as uniforms, which dkgl sets to the values of a set the
    // pack lacks; its key is the zero sources' with renderer/dkgl/mode_template.h's marker.
    write_gl_program(
        zero_vs, zero_fs + std::string(dkgl::detail::kGenericMarker), compile(vs, fs, "modes as uniforms")
    );
    // Exact programs: every mode 0, and each set of mode_variants.txt this shader has all the modes of.
    write_gl_program(zero_vs, zero_fs, compile(zero_vs, zero_fs, "every mode 0"));
    for (const auto& set : m_gl_variants) {
        std::vector<int> values = zero;
        bool all = true;
        for (const auto& [mode, value] : set) {
            const auto at = std::find(modes.begin(), modes.end(), mode);
            all = all && at != modes.end();
            if (at != modes.end()) {
                values[static_cast<std::size_t>(at - modes.begin())] = value;
            }
        }
        if (all) {
            const std::string v = specialise(vs, values), f = specialise(fs, values);
            write_gl_program(v, f, compile(v, f, "exact modes"));
        }
    }
}

}  // namespace openrac::shader_compiler
