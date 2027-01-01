// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The file of glyph pages (renderer/textures/glyph_pages.h): read back as written, and what is left
// of a damaged one.
#include <filesystem>
#include <fstream>
#include <vector>

#include "check.h"
#include "renderer/textures/glyph_pages.h"

using namespace openrac::renderer;
namespace fs = std::filesystem;

int main() {
    const fs::path file = fs::temp_directory_path() / "openrac-glyph-pages-test.bin";
    fs::remove(file);
    CHECK(read_glyph_pages(file, 4).empty());  // no file

    std::vector<GlyphPage> pages{{2, 3, false, {1, 2, 3, 4, 5, 6}}, {4, 1, true, {255, 0, 128, 7}}};
    CHECK(write_glyph_pages(file, pages));
    CHECK(read_glyph_pages(file, 4) == pages);
    CHECK(read_glyph_pages(file, 1) == std::vector(pages.begin(), pages.begin() + 1));
    pages.push_back({1, 1, false, {9}});
    CHECK(write_glyph_pages(file, pages));  // over the one that is there
    CHECK(read_glyph_pages(file, 4) == pages);

    // Cut short in the last page: the ones before it.
    fs::resize_file(file, fs::file_size(file) - 1);
    CHECK(read_glyph_pages(file, 4) == std::vector(pages.begin(), pages.begin() + 2));

    // Sizes no page has, and another file.
    const auto words = [&](const std::vector<std::uint32_t>& all) {
        std::ofstream(file, std::ios::binary)
            .write(reinterpret_cast<const char*>(all.data()), static_cast<std::streamsize>(all.size() * 4));
    };
    words({0x31504C47, 0xFFFFFFFF, 0xFFFFFFFF, 0, 0});
    CHECK(read_glyph_pages(file, 4).empty());
    words({0x31504C47, 0, 5, 0, 0});
    CHECK(read_glyph_pages(file, 4).empty());
    words({0x12345678, 1, 1, 0, 0});
    CHECK(read_glyph_pages(file, 4).empty());
    fs::remove(file);
    CHECK(!write_glyph_pages(file / "no" / "folder", pages));
    return openrac::test::result();
}
