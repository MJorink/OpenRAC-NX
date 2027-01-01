// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

// The secure datagrams of rac4_mp_live: voice/transport.cpp, as the game's window has them.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

#include "common/env.h"
#include "openrac/game_host.h"
#include "openrac/host_env.h"
#include "openrac/player_login.h"
#include "openrac/transport.h"
#include "program/options.h"
#include "voice/transport.h"

namespace {
std::optional<openrac::voice::Transport> udp;
}

extern "C" {
void live_udp_open(openrac_transport* link, int32_t session, const uint8_t* offer, size_t size) {
    openrac_peer peer{};

    udp.reset();

    if (openrac_transport_peer(link, &peer)) {
        udp.emplace().setup(peer, {offer, size}, static_cast<std::uint32_t>(session));
    }
}

void live_udp_close() {
    udp.reset();
}

int live_udp_send(void*, const uint8_t* body, size_t size) {
    return udp && udp->send(openrac::voice::Kind::State, {body, size});
}

size_t live_udp_receive(void*, uint8_t* body, size_t capacity) {
    unsigned dropped = 0;

    return udp ? udp->state({body, capacity}, dropped) : 0;
}

int live_input_send(void*, const uint8_t* body, size_t size) {
    return udp && udp->send(openrac::voice::Kind::Input, {body, size});
}

size_t live_input_receive(void*, uint8_t* body, size_t capacity) {
    return udp ? udp->input({body, capacity}) : 0;
}
}

// What the runtime and the launcher give the client.
namespace openrac::program {
std::filesystem::path data_home() {
    return openrac_env_string("OPENRAC_LIVE_HOME");
}
}  // namespace openrac::program

extern "C" {
uint8_t* openrac_guest_base;

const char* openrac_build_commit(void) {
    return "live";
}

// Reads the same snapshot as the game while the test supplies its own build name.
const char* openrac_env_string(const char* name) {
    const auto var = openrac::env::find(name);

    // The test treats an unknown option like an unset one.
    if (!var) {
        return nullptr;
    }

    const auto value = openrac::env::value(*var);

    // A present but empty string still turns on a switch that checks for presence.
    return value ? value->data() : nullptr;
}

openrac_online_mod openrac_game_online_mod(unsigned) {
    return {};
}

int openrac_player_signed(void) {
    return 0;
}

// OPENRAC_LIVE_SIGN is a command that prints a player's proof for "hub" or "game" and a challenge.
openrac_login_result openrac_player_answer(
    int hub, const char* challenge, size_t length, char* answer, size_t capacity
) {
    const char* guest = openrac_env_string("OPENRAC_LIVE_GUEST");
    const char* sign = openrac_env_string("OPENRAC_LIVE_SIGN");

    if (guest) {
        std::snprintf(answer, capacity, "%s", guest);
        return OPENRAC_LOGIN_GUEST;
    }

    const std::string words(challenge, length);

    answer[0] = 0;

    // A challenge has letters, digits, colons and hyphens alone: nothing for the shell to read.
    if (sign
        && words.find_first_not_of(
               "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-"
           ) == std::string::npos) {
        const auto command = std::string(sign) + (hub ? " hub " : " game ") + words;

#ifdef _WIN32
        if (FILE* from = _popen(command.c_str(), "r")) {
#else
        if (FILE* from = popen(command.c_str(), "r")) {
#endif
            answer[std::fread(answer, 1, capacity - 1, from)] = 0;
#ifdef _WIN32
            _pclose(from);
#else
            pclose(from);
#endif
        }
    }

    return answer[0] ? OPENRAC_LOGIN_PLAYER : OPENRAC_LOGIN_FAILED;
}
}
