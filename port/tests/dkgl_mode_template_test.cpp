// SPDX-License-Identifier: GPL-3.0-or-later
// renderer/dkgl/mode_template.h. With two arguments (a program's .vert and .frag, as dkgl wrote them
// to dkgl-missing), prints the keys of the shader pack programs dkgl looks for in their place.
#include "renderer/dkgl/mode_template.h"
#include "tests/check.h"
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
using namespace openrac::dkgl::detail;

static std::uint64_t fnv(const std::string& a, const std::string& b) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (const std::string* s : {&a, &b}) {
        for (const char c : *s) h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
        h *= 0x100000001b3ull;
    }
    return h;
}

static std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

int main(int argc, char** argv) {
    if (argc == 3) {
        std::string v = read(argv[1]), f = read(argv[2]);
        std::vector<ModeValue> values;
        const auto names = mode_names(v, f);
        const bool found = zero_mode_constants(v, names, values) | zero_mode_constants(f, names, values);
        std::printf("every mode 0: %016llx%s\ngeneric: %016llx\n", static_cast<unsigned long long>(fnv(v, f)),
                    found ? "" : " (no modes)",
                    static_cast<unsigned long long>(fnv(v, f + std::string(kGenericMarker))));
        for (const auto& m : values) std::printf("  %s=%d\n", m.name.c_str(), m.value);
        return 0;
    }
    // As renderer/gl/shader_variants.cpp's specialise writes them.
    const std::string vertex = "#version 410 core\n// openrac_mode: glow_pass metal_pass\n"
                               "const int glow_pass = int(0x00000001u);\nvoid main() {}\n";
    const std::string fragment = "#version 410 core\n// openrac_mode: metal_pass\n"
                                 "// openrac_mode: split\nconst int metal_pass = int(0x0000000au);\n"
                                 "const int split = int(0xffffffffu);\nconst int not_split = int(0x00000003u);\n";
    auto names = mode_names(vertex, fragment);
    CHECK((names == std::vector<std::string>{"glow_pass", "metal_pass", "split"}));
    std::string v = vertex, f = fragment;
    std::vector<ModeValue> values;
    CHECK(zero_mode_constants(v, names, values));
    CHECK(zero_mode_constants(f, names, values));
    CHECK(v.find("const int glow_pass = int(0x00000000u);") != std::string::npos);
    CHECK(f.find("const int metal_pass = int(0x00000000u);") != std::string::npos);
    CHECK(f.find("const int split = int(0x00000000u);") != std::string::npos);
    CHECK(f.find("const int not_split = int(0x00000003u);") != std::string::npos);  // not a mode
    CHECK(values.size() == 3);
    CHECK(values[0].name == "glow_pass" && values[0].value == 1);
    CHECK(values[1].name == "metal_pass" && values[1].value == 10);
    CHECK(values[2].name == "split" && values[2].value == -1);
    // Zeroing again changes nothing; a source without modes has none.
    const std::string zeroed = v;
    std::vector<ModeValue> again;
    zero_mode_constants(v, names, again);
    CHECK(v == zeroed && again.size() == 1 && again[0].value == 0);
    std::string plain = "void main() {}\n";
    std::vector<ModeValue> none;
    CHECK(!zero_mode_constants(plain, mode_names(plain, plain), none) && none.empty());
    std::puts("PASS: mode constants found, values read, sources zeroed, other constants kept");
    return openrac::test::result();
}
