// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The textures a game swaps in place: which there are, and the number of the one loaded for each.

#pragma once

#include <array>
#include <cstddef>

namespace openrac::scene {

// How many kinds of swap the games have, each with one number.
inline constexpr std::size_t kSwapKinds = 3;

// The place of the ship's picture (its paint jobs) in a list of the swapped textures.
inline constexpr std::size_t kShipPaintSwap = 0;

// The place of Clank's picture (his skins) in a list of the swapped textures.
inline constexpr std::size_t kClankSkinSwap = 1;

// The place of the player's paint job (Deadlocked), and how many pictures one has at most: they
// change together, by the one number.
inline constexpr std::size_t kPlayerPaintSwap = 2;
inline constexpr std::size_t kPlayerPaintPictures = 4;

// How many textures a game can swap in place: the ship's, Clank's and the paint job's.
inline constexpr std::size_t kTextureSwaps = kPlayerPaintSwap + kPlayerPaintPictures;

// Returns which number of TextureVariants picks the picture of swapped texture `swap`.
constexpr std::size_t swap_kind(std::size_t swap) {
    return swap < kPlayerPaintSwap ? swap : kPlayerPaintSwap;
}

// The picture the game has loaded for each kind of swap, by the game's number; -1 for none, which
// keeps the one bound.
using TextureVariants = std::array<int, kSwapKinds>;

// Returns `number` when it names one of `count` pictures, else -1.
constexpr int known_variant(int number, int count) {
    return number >= 0 && number < count ? number : -1;
}

}  // namespace openrac::scene
