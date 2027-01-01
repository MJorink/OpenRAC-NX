// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
#include "renderer/textures/glyph_pages.h"

#include <array>
#include <fstream>
#include <ios>
#include <system_error>
#include <utility>

namespace openrac::renderer {
namespace {

// A file: kMagic, then for each page its width, height and `full` (32 bits each, the machine's order)
// and its alpha.
constexpr std::uint32_t kMagic = 0x31504C47;  // "GLP1"
constexpr std::uint32_t kLargest = 1024;      // a side of a texture the chip samples

template <typename T>
bool get(std::ifstream& in, T* to, std::size_t count) {
    const auto size = static_cast<std::streamsize>(count * sizeof(T));
    return in.read(reinterpret_cast<char*>(to), size) && in.gcount() == size;
}

template <typename T>
void put(std::ofstream& out, const T* from, std::size_t count) {
    out.write(reinterpret_cast<const char*>(from), static_cast<std::streamsize>(count * sizeof(T)));
}

}  // namespace

std::vector<GlyphPage> read_glyph_pages(const std::filesystem::path& file, std::size_t most) {
    std::vector<GlyphPage> pages;
    std::ifstream in(file, std::ios::binary);
    std::uint32_t magic = 0;
    if (!in || !get(in, &magic, 1) || magic != kMagic) {
        return pages;
    }
    std::array<std::uint32_t, 3> head{};
    while (pages.size() < most && get(in, head.data(), head.size())) {
        const auto [width, height, full] = head;
        if (width == 0 || height == 0 || width > kLargest || height > kLargest || full > 1) {
            break;
        }
        GlyphPage page{static_cast<int>(width), static_cast<int>(height), full != 0, {}};
        page.alpha.resize(static_cast<std::size_t>(width) * height);
        if (!get(in, page.alpha.data(), page.alpha.size())) {
            break;
        }
        pages.push_back(std::move(page));
    }
    return pages;
}

bool write_glyph_pages(const std::filesystem::path& file, const std::vector<GlyphPage>& pages) {
    std::filesystem::path beside = file;
    beside += ".new";
    {
        std::ofstream out(beside, std::ios::binary | std::ios::trunc);
        put(out, &kMagic, 1);
        for (const GlyphPage& page : pages) {
            const std::array<std::uint32_t, 3> head{
                static_cast<std::uint32_t>(page.width), static_cast<std::uint32_t>(page.height), page.full ? 1u : 0u
            };
            put(out, head.data(), head.size());
            put(out, page.alpha.data(), page.alpha.size());
        }
        out.close();
        if (!out) {
            return false;
        }
    }
    // The SD card's file system does not rename onto a file that is there.
    std::error_code error;
    std::filesystem::remove(file, error);
    std::filesystem::rename(beside, file, error);
    return !error;
}

}  // namespace openrac::renderer
