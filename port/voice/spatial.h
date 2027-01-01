// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

// Coordinates come from the frame rendered for the local listener, including spectator views.
#pragma once

#include <miniaudio.h>

#include "codec.h"
#include "taunter/api/voice_source.h"

namespace openrac::voice {

using Vector = std::array<float, 3>;
using Mono = std::array<float, kBlock>;
using Stereo = std::array<float, kBlock * 2>;

struct Listener {
    Vector eye{}, left{};
    bool spatial = false, mono = false;
    Vector front{}, up{};  // The camera's other two rows; zero when they are not known.
    // Team mates speak from where they are, and over a radio when that is far (taunter/effects/team_radio.h).
    bool radio = false;
};

struct Source {
    std::uint32_t session = 0;
    int slot = -1;
    int team = -1;
    float volume = 1;
    Vector position{};
    bool located = false;
    float walls = 0;  // How much of him stands behind walls, 0 to 1.
};

// Returns where `source` is for `listener`, for the sound engine: in the middle, as team radio is, when it has
// no place or the camera makes no sense.
taunter::SoundSpot place_of(const Listener& listener, const Source& source);

class Spatial {
public:
    Spatial();
    ~Spatial();
    Spatial(const Spatial&) = delete;
    Spatial& operator=(const Spatial&) = delete;
    void render(const Listener& listener, const Source& source, const Mono& input, Stereo& out);

private:
    ma_spatializer_listener listener_{};
    ma_spatializer spatializer_{};
    bool ready_ = false;
    bool listener_ready_ = false;
};
}  // namespace openrac::voice
