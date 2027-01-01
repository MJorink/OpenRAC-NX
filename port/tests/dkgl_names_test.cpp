// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// dkgl's object names (polaris/backends/dkgl/names.h) against a plain map, through a long run of names made,
// put, erased and cleared, with names past the table too.

#include <cstdint>
#include <cstdio>
#include <map>

#include "polaris/backends/dkgl/names.h"

int main() {
    using openrac::dkgl::detail::Names;
    int failed = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok && ++failed <= 10) {
            std::printf("failed: %s\n", what);
        }
    };
    Names<int> names;
    std::map<std::uint32_t, int> model;
    std::uint32_t seed = 1;
    const auto random = [&](std::uint32_t n) {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) % n;
    };
    const auto any = [&] { return random(8) == 0 ? Names<int>::kTable - 2 + random(5) : random(400); };
    for (int i = 0; i < 200000; ++i) {
        const std::uint32_t op = random(100);
        if (op < 10 && names.next < 400) {
            const std::uint32_t name = names.next;
            const bool there = model.contains(name);
            check(names.make() == name, "make returns the next name");
            if (!there) {
                model[name] = 0;
            }
        } else if (op < 35) {
            const std::uint32_t name = any();
            names.put(name, i);
            model.emplace(name, i);
        } else if (op < 60) {
            const std::uint32_t name = any();
            names.erase(name);
            model.erase(name);
        } else if (op == 99 && random(200) == 0) {
            names.clear();
            model.clear();
        }
        const std::uint32_t name = any();
        const int* found = names.find(name);
        const auto it = model.find(name);
        check((found != nullptr) == (it != model.end()), "found as in the map");
        check(found == nullptr || it == model.end() || *found == it->second, "the same object");
    }
    // A pointer holds while other names come and go.
    names.clear();
    names.put(5, 55);
    const int* five = names.find(5);
    for (std::uint32_t n = 6; n < 5000; ++n) {
        names.put(n, 0);
    }
    check(names.find(5) == five && *five == 55, "an object does not move");
    std::printf(failed == 0 ? "ok\n" : "%d failed\n", failed);
    return failed != 0;
}
