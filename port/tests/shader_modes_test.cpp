// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// shader_modes::declares_uniform against the regular expressions it replaced: chosen declarations,
// and random texts put together from the pieces that matter to them.

#include <random>
#include <regex>
#include <string>
#include <vector>

#include "renderer/gl/shader_modes.h"
#include "tests/check.h"

namespace {

using openrac::renderer::shader_modes::declares_uniform;

std::regex expression(const std::string& name, bool block) {
    const std::string pattern =
        block ? "\\buniform\\s+" + name + "\\s*\\{"
              : "\\buniform\\s+\\w+\\s+[^;{}]*\\b" + name + "\\b[^;{}]*;";
    return std::regex(pattern);
}

}  // namespace

int main() {
    CHECK(declares_uniform("uniform int a;", "a"));
    CHECK(declares_uniform("uniform vec4 a[3], b;", "b"));
    CHECK(declares_uniform("layout(std140) uniform Tuning { vec4 t; };", "Tuning", true));
    CHECK(!declares_uniform("layout(std140) uniform Tuning { vec4 t; };", "t"));
    CHECK(!declares_uniform("uniform int ab;", "a"));
    CHECK(!declares_uniform("xuniform int a;", "a"));
    CHECK(!declares_uniform("uniform int a", "a"));
    CHECK(!declares_uniform("", "a"));
    CHECK(!declares_uniform("uniform int a;", ""));

    const std::string pieces[] = {"uniform", "uniform", "a",  "b", "ab", "vec4", " ", " ",
                                  "\n",      "\t",      ";",  "{", "}",  ",",    "[2]", "_", "=", "/"};
    std::mt19937 random(1);
    struct Asked {
        std::string name;
        bool block;
        std::regex regex;
    };
    std::vector<Asked> asked;
    for (const char* name : {"a", "ab", "uniform"}) {
        for (const bool block : {false, true}) {
            asked.push_back({name, block, expression(name, block)});
        }
    }
    int declared = 0;
    for (int i = 0; i < 60000; ++i) {
        // Half begin as a declaration, or random pieces would seldom make one.
        std::string source = i % 2 != 0 ? "uniform vec4 " : i % 4 != 0 ? "uniform " : "";
        for (unsigned n = random() % 14; n > 0; --n) {
            source += pieces[random() % std::size(pieces)];
        }
        for (const Asked& ask : asked) {
            const bool wanted = std::regex_search(source, ask.regex);
            declared += wanted;
            CHECK(declares_uniform(source, ask.name, ask.block) == wanted);
        }
    }
    CHECK(declared > 500);
    return openrac::test::result();
}
