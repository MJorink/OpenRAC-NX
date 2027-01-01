// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Counts the samples of single draws with OpenGL's queries (sample_counter.h).

#include "polaris/backends/opengl/sample_counter.h"

#include "polaris/backends/opengl/numbers.h"

namespace openrac::renderer::gpu::opengl {

void SampleCounter::begin(const Calls& calls, std::uint32_t number, bool es) {
    GLuint query = 0;

    // One whose count was read serves again.
    if (m_free.empty()) {
        calls.GenQueries(1, &query);
    } else {
        query = m_free.back();
        m_free.pop_back();
    }

    const GLenum kind = es ? GL_ANY_SAMPLES_PASSED : GL_SAMPLES_PASSED;

    calls.BeginQuery(kind, query);
    m_pending.push_back({.query = query, .number = number, .kind = kind});
}

void SampleCounter::end(const Calls& calls) {
    calls.EndQuery(m_pending.back().kind);
}

std::vector<SampleCount> SampleCounter::take(const Calls& calls) {
    std::vector<SampleCount> counts;

    // The counts come back in the order of the draws.
    while (!m_pending.empty()) {
        const Pending& oldest = m_pending.front();
        GLuint back = 0;

        calls.GetQueryObjectuiv(oldest.query, GL_QUERY_RESULT_AVAILABLE, &back);

        // Nor are those after it.
        if (back == 0) {
            break;
        }

        GLuint samples = 0;

        calls.GetQueryObjectuiv(oldest.query, GL_QUERY_RESULT, &samples);
        counts.push_back(
            {.number = oldest.number, .samples = samples, .exact = oldest.kind == GL_SAMPLES_PASSED}
        );
        m_free.push_back(oldest.query);
        m_pending.pop_front();
    }

    return counts;
}

void SampleCounter::release(const Calls& calls) {
    // Those still waited for are dropped.
    for (const Pending& pending : m_pending) {
        m_free.push_back(pending.query);
    }

    calls.DeleteQueries(static_cast<GLsizei>(m_free.size()), m_free.data());
    m_pending.clear();
    m_free.clear();
}

}  // namespace openrac::renderer::gpu::opengl
