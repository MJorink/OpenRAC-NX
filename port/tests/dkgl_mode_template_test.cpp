// SPDX-License-Identifier: GPL-3.0-or-later
// polaris/backends/dkgl/mode_template.h: the mode values read back out of a program's sources.
#include <string>

#include "polaris/backends/dkgl/mode_template.h"
#include "tests/check.h"

int main() {
    using openrac::dkgl::detail::mode_constants;

    // As the OpenGL backend writes them (polaris/backends/opengl/executables.cpp, with_modes).
    const std::string vertex = "#version 410 core\n// openrac_mode: glow_pass metal_pass\n"
                               "const int glow_pass = 1;\nvoid main() {}\n";
    const std::string fragment = "#version 410 core\n// openrac_mode: metal_pass\n"
                                 "// openrac_mode: split\nconst int metal_pass = 10;\n"
                                 "const int split = -1;\nconst int not_split = 3;\n";
    const auto values = mode_constants(vertex, fragment);

    CHECK(values.size() == 3);
    CHECK(values[0].name == "glow_pass" && values[0].value == 1);
    CHECK(values[1].name == "metal_pass" && values[1].value == 10);
    CHECK(values[2].name == "split" && values[2].value == -1);

    // The program whose modes are uniforms, and one without modes, have none.
    const std::string uniforms = "// openrac_mode: split\nuniform int split;\n";

    CHECK(mode_constants(uniforms, uniforms).empty());
    CHECK(mode_constants("void main() {}\n", "void main() {}\n").empty());

    return openrac::test::result();
}
