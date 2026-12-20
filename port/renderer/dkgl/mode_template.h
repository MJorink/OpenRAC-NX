// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Feature-mode programs on deko3d (renderer/dkgl/dkgl.h). OpenGL links one program for each set of
// mode values a draw uses, each mode's `uniform int NAME;` replaced by
// `const int NAME = int(0x%08xu);` (renderer/gl/shader_variants.cpp, specialise). The shader pack
// cannot hold every set. It holds the sets renderer/dkgl/mode_variants.txt names (and every mode 0)
// as they are, and the program with the modes left as uniforms under kGenericMarker's key: the
// sources with every mode's value 0, kGenericMarker after the fragment stage's
// (openrac-shader-compiler --dkgl-programs). A set of values the pack lacks is drawn with that one,
// its values written into the uniforms. Pure text work: no deko3d.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "renderer/gl/shader_modes.h"

namespace openrac::dkgl::detail {

// Ends the generic program's fragment source in its key (never in a source given to a compiler).
inline constexpr std::string_view kGenericMarker = "\n// dkgl: feature modes as uniforms\n";

struct ModeValue {
    std::string name;
    std::int32_t value = 0;
};

// The modes `vertex` and `fragment` name in their "// openrac_mode:" lines, each once.
inline std::vector<std::string> mode_names(const std::string& vertex, const std::string& fragment) {
    std::vector<std::string> names;
    renderer::shader_modes::append_names(vertex, names);
    renderer::shader_modes::append_names(fragment, names);
    return names;
}

// Sets each of `names`' constant in `source` (`const int NAME = int(0xXXXXXXXXu);`, as specialise
// writes it) to 0 and adds its value to `values`, once a name (in a stage that lacks it, nothing).
// True when anything was found.
inline bool zero_mode_constants(
    std::string& source, const std::vector<std::string>& names, std::vector<ModeValue>& values
) {
    bool found = false;
    for (const std::string& name : names) {
        const std::string head = "const int " + name + " = int(0x";
        for (std::size_t at = source.find(head); at != std::string::npos;
             at = source.find(head, at + 1)) {
            if (at > 0 && renderer::shader_modes::glsl_name_char(source[at - 1])) {
                continue;
            }
            const std::size_t digits = at + head.size();
            if (source.compare(digits + 8, 3, "u);") != 0) {
                continue;
            }
            std::uint32_t value = 0;
            bool hex = true;
            for (std::size_t i = digits; i < digits + 8; ++i) {
                const char c = source[i];
                const int d = c >= '0' && c <= '9'   ? c - '0'
                              : c >= 'a' && c <= 'f' ? c - 'a' + 10
                              : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                     : -1;
                if (d < 0) {
                    hex = false;
                    break;
                }
                value = value << 4 | std::uint32_t(d);
            }
            if (!hex) {
                continue;
            }
            source.replace(digits, 8, "00000000");
            bool known = false;
            for (const ModeValue& v : values) {
                known = known || v.name == name;
            }
            if (!known) {
                values.push_back({name, static_cast<std::int32_t>(value)});
            }
            found = true;
            break;
        }
    }
    return found;
}

}  // namespace openrac::dkgl::detail
