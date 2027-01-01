// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "spatial.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace openrac::voice {

namespace {

// Where a team mate begins to come over the radio, and from where on he does alone, in the game's units. START
// VALUES.
constexpr float kNear = 20.0f;
constexpr float kFar = 40.0f;

// Returns the length of `distance` along the camera's row `row`, or nothing when that is none. A row is about one
// unit long.
std::optional<float> along(const Vector& distance, const Vector& row) {
    float sum = 0.0f;
    float square = 0.0f;

    for (std::size_t i = 0; i < 3; ++i) {
        sum += distance[i] * row[i];
        square += row[i] * row[i];
    }

    // The same limits as in Spatial::render.
    if (!(square > 0.8f && square < 1.2f)) {
        return std::nullopt;
    }

    return sum / std::sqrt(square);
}

}  // namespace

taunter::SoundSpot place_of(const Listener& listener, const Source& source) {
    Vector distance{};
    float squared = 0.0f;

    for (std::size_t i = 0; i < 3; ++i) {
        distance[i] = source.position[i] - listener.eye[i];
        squared += distance[i] * distance[i];
    }

    const std::optional<float> left = along(distance, listener.left);

    if (!(listener.spatial || listener.radio) || !source.located || !left
        || !(squared > 0.0001f && squared < 1.0e10f)) {
        return {.radio = listener.radio ? 1.0f : 0.0f};
    }

    const std::optional<float> up = along(distance, listener.up);
    const std::optional<float> front = along(distance, listener.front);
    // Without those rows it is somewhere in front, as far as it is.
    const float rest = std::sqrt(std::max(0.0f, squared - *left * *left));
    const bool known = up.has_value() && front.has_value();

    return {
        .placed = true,
        .centred = listener.mono,
        .direction = {-*left, known ? *up : 0.0f, known ? *front : rest},
        .walls = source.walls,
        .radio = listener.radio
                     ? std::clamp((std::sqrt(squared) - kNear) / (kFar - kNear), 0.0f, 1.0f)
                     : 0.0f,
    };
}

Spatial::Spatial() {
    const auto listener = ma_spatializer_listener_config_init(2);
    listener_ready_ = ma_spatializer_listener_init(&listener, nullptr, &listener_) == MA_SUCCESS;
    auto config = ma_spatializer_config_init(1, 2);
    config.minDistance = 8;
    config.maxDistance = 80;
    config.minGain = 0.16F;
    config.dopplerFactor = 0;
    config.gainSmoothTimeInFrames = kBlock;
    ready_ = listener_ready_ && ma_spatializer_init(&config, nullptr, &spatializer_) == MA_SUCCESS;
}

Spatial::~Spatial() {
    if (ready_) {
        ma_spatializer_uninit(&spatializer_, nullptr);
    }
    if (listener_ready_) {
        ma_spatializer_listener_uninit(&listener_, nullptr);
    }
}

void Spatial::render(
    const Listener& listener, const Source& source, const Mono& input, Stereo& out
) {
    if (ready_ && listener.spatial && source.located) {
        // Project into listener space. Fold elevation and depth onto the front hemisphere for
        // stereo while preserving the full 3D distance. The game's second camera row points left.
        float right = 0, squared = 0, axis = 0;
        for (std::size_t i = 0; i < 3; ++i) {
            const float distance = source.position[i] - listener.eye[i];
            squared += distance * distance;
            right -= distance * listener.left[i];
            axis += listener.left[i] * listener.left[i];
        }
        if (std::isfinite(squared) && squared > 0.0001F && squared < 1.0e10F && axis > .8F
            && axis < 1.2F) {
            right = listener.mono ? 0 : right / std::sqrt(axis);
            const float depth = std::sqrt(std::max(0.0F, squared - right * right));
            ma_spatializer_set_position(&spatializer_, right, 0, -depth);
            if (ma_spatializer_process_pcm_frames(
                    &spatializer_, &listener_, out.data(), input.data(), kBlock
                )
                == MA_SUCCESS) {
                if (listener.mono) {
                    for (std::size_t i = 0; i < out.size(); i += 2) {
                        out[i] = out[i + 1] = (out[i] + out[i + 1]) * .5F;
                    }
                }
                return;
            }
        }
    }
    // Staging, team radio, missing map and stale camera snapshots are centred.
    for (std::size_t i = 0; i < input.size(); ++i) {
        out[2 * i] = out[2 * i + 1] = input[i];
    }
}
}  // namespace openrac::voice
