// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// How many samples each counted draw passed (polaris/gpu/sample_counts.h).

#pragma once

#include <cstdint>
#include <deque>
#include <vector>

#include "polaris/backends/opengl/calls.h"
#include "polaris/gpu/sample_counts.h"

namespace openrac::renderer::gpu::opengl {

class SampleCounter {
public:
    // Starts to count what is drawn from now under `number`. OpenGL ES (`es`) only tells whether
    // any sample passed.
    void begin(const Calls& calls, std::uint32_t number, bool es);

    // Ends the count that begin() started.
    void end(const Calls& calls);

    // Returns the counts that came back, without waiting for the others.
    [[nodiscard]] std::vector<SampleCount> take(const Calls& calls);

    // Frees the queries.
    void release(const Calls& calls);

private:
    // A count that is not back yet.
    struct Pending {
        GLuint query = 0;
        std::uint32_t number = 0;
        GLenum kind = 0;  // What the query counts.
    };

    std::deque<Pending> m_pending;  // The oldest first.
    std::vector<GLuint> m_free;     // Queries that can be used again.
};

}  // namespace openrac::renderer::gpu::opengl
