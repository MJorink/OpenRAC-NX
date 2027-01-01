// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Feature-mode programs on deko3d (dkgl.h). The OpenGL backend draws with a program whose modes are
// uniforms, and links another for each set of mode values a draw uses, each mode's
// `uniform int NAME;` replaced by `const int NAME = VALUE;` (polaris/backends/opengl/executables.cpp,
// with_modes). The shader pack holds the first, every mode 0, and the sets mode_variants.txt names
// (openrac-shader-compiler --dkgl-programs). A set the pack lacks fails to link, and the backend
// goes on with the first. This reads such a set back out of its sources, to name it in the log. Pure
// text work: no deko3d.

#pragma once

#include <charconv>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "polaris/core/shader_modes.h"

namespace openrac::dkgl::detail {

struct ModeValue {
    std::string name;
    int value = 0;
};

// Returns the modes that `vertex` and `fragment` name in their "// openrac_mode:" lines and have as
// constants, each once with its value; none for a program without modes, or with them as uniforms.
inline std::vector<ModeValue> mode_constants(
    const std::string& vertex, const std::string& fragment
) {
    std::vector<std::string> names;
    std::vector<ModeValue> values;

    renderer::shader_modes::append_names(vertex, names);
    renderer::shader_modes::append_names(fragment, names);

    // Either stage may be the one that has it.
    for (const std::string& name : names) {
        const std::string head = "const int " + name + " = ";

        for (const std::string* source : {&vertex, &fragment}) {
            const std::size_t at = source->find(head);

            if (at == std::string::npos) {
                continue;
            }

            const char* const from = source->data() + at + head.size();
            const char* const end = source->data() + source->size();
            int value = 0;
            const auto [stop, error] = std::from_chars(from, end, value);

            if (error == std::errc{} && stop != end && *stop == ';') {
                values.push_back({name, value});
                break;
            }
        }
    }

    return values;
}

}  // namespace openrac::dkgl::detail
