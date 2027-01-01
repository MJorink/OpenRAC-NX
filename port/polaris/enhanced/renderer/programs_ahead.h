// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Every program of the renderer, made on a first run behind the menus: a level draws with some of
// them only, so the others would each stop the game where they are first needed.
//
// The recipes that fill the shader package (core/shader_recipe.h) name every program there is. The
// graphics backend knows from the pipeline seed which of them the games draw with, and in what
// ways, and makes those. Later runs have them in the driver's cache.
#pragma once

#include <cstddef>
#include <vector>

#include "polaris/core/shader_recipe.h"

namespace openrac::enhanced {

// The programs while they are made. Only the thread that draws uses it.
class ProgramsAhead {
public:
    // Lists the recipes, which gpu::wants_programs() asked for.
    explicit ProgramsAhead(bool enhanced);

    // Links the programs wanted for about `seconds`, and leaves their pipelines to the driver
    // (gpu::prepare_draws). Returns the share of the recipes seen, 1 for all of them.
    [[nodiscard]] float link(double seconds);

    // Whether every recipe is seen.
    [[nodiscard]] bool linked() const { return m_next == m_recipes.entries.size(); }

    // Lets the programs go once the driver is done; the levels take what was made for them.
    // `whole`: all of it was made, so no later run does it again.
    void release(bool whole);

private:
    bool m_enhanced;  // Whether they are the Enhanced graphics'.
    renderer::ShaderRecipes m_recipes;
    std::size_t m_next = 0;            // The first recipe not seen yet.
    std::vector<unsigned> m_programs;  // Kept until release(), as the driver works on them.
};

}  // namespace openrac::enhanced
