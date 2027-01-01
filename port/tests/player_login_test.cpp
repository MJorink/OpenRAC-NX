// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A guest has no signer and reveals only a different id to each server.
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#if !defined(_WIN32) && !defined(__ANDROID__)
#include <unistd.h>
#endif
#include <chrono>
#include <string>
#include <thread>

#include "openrac/game_host.h"
#include "openrac/host_env.h"
#include "openrac/player_login.h"
#include "tests/check.h"

const char* openrac_game_card_dir = nullptr;

namespace {
bool has_signer;

// Only the pumping thread receives the result. The worker gets its own copy of this record.
struct Request {
    std::thread::id caller;  // Thread that submitted the request.
    int* result;             // Owned by the test until the callback.
    int value;               // Input replaced with the worker's answer.
};

// An inline implementation would run on the caller and produce a different answer.
void compute(void* record) {
    auto& request = *static_cast<Request*>(record);

    // Only the worker may advance the copied value.
    if (std::this_thread::get_id() != request.caller) {
        ++request.value;
    }
}

// The pump delivers the copy back to the thread that posted it.
void deliver(void* record) {
    const auto& request = *static_cast<Request*>(record);

    CHECK(std::this_thread::get_id() == request.caller);
    *request.result = request.value;
}

// Posting owns a copy and callbacks run only when the caller pumps.
void test_background_request() {
    int result = 0;
    Request request{std::this_thread::get_id(), &result, 1};

    // An unavailable worker cannot deliver a callback.
    if (!openrac_player_post(compute, deliver, &request, sizeof request)) {
        CHECK(false);
        return;
    }

    request.value = 0;
    CHECK(result == 0);

    // Bound the test if a regression loses the reply.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!result && std::chrono::steady_clock::now() < deadline) {
        openrac_player_pump();
        std::this_thread::yield();
    }

    CHECK(result == 2);
    CHECK(request.value == 0);
}
}  // namespace

extern "C" const char* openrac_env_string(const char* name) {
    if (has_signer && std::strcmp(name, "OPENRAC_SIGNER") == 0) {
        return "pipe";
    }
    return std::strcmp(name, "OPENRAC_IDENTITY_KEY") == 0 ? "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"
                                                          : nullptr;
}

int main() {
    char answer[1025];
    std::string challenge = "openrac-challenge-v1:GAME:" + std::string(64, 'b') + ":"
                            + std::string(64, 'c') + ":100:" + std::string(128, 'd');
    if (openrac_player_answer(0, challenge.data(), challenge.size(), answer, sizeof answer)
        != OPENRAC_LOGIN_GUEST) {
        return 1;
    }
    if (std::strcmp(answer, "2a7f675ccb79a8e5d0941d54197a970fab55132f8b3c51d4a48886a0dec48501")
        != 0) {
        return 2;
    }
    if (openrac_player_answer(1, challenge.data(), challenge.size(), answer, sizeof answer)
        != OPENRAC_LOGIN_FAILED) {
        return 3;
    }
    if (openrac_player_answer(0, challenge.data(), challenge.size(), answer, 64)
        != OPENRAC_LOGIN_FAILED) {
        return 4;
    }
    challenge[60] = '\n';
    if (openrac_player_answer(0, challenge.data(), challenge.size(), answer, sizeof answer)
        != OPENRAC_LOGIN_FAILED) {
        return 5;
    }
    for (std::size_t n = 0; n < 256; ++n) {
        if (openrac_player_answer(0, challenge.data(), n, answer, sizeof answer)
            != OPENRAC_LOGIN_FAILED) {
            return 6;
        }
    }
    // Only a fully published copy can be acknowledged. Retries keep one file.
    const auto directory = std::filesystem::current_path() / "player_login_test_card";
    if (!std::filesystem::create_directory(directory)) {
        return 7;
    }
    const auto card = directory.string();
    openrac_game_card_dir = card.c_str();
    std::array<uint8_t, 300> receipt{1, 2, 3};
    if (openrac_player_result(receipt.data(), 64)
        || !openrac_player_result(receipt.data(), receipt.size())
        || !openrac_player_result(receipt.data(), receipt.size())) {
        return 8;
    }
    auto files = std::filesystem::directory_iterator(directory / "results");
    std::array<uint8_t, 300> copy{};
    std::ifstream file(files->path(), std::ios::binary);
    file.read(reinterpret_cast<char*>(copy.data()), copy.size());
    file.close();
    const bool ok = file && copy == receipt && ++files == std::filesystem::directory_iterator();
    std::filesystem::remove_all(directory);
    if (!ok) {
        return 9;
    }
    if (openrac_player_social("buddies", answer, sizeof answer)) {
        return 10;
    }
#if !defined(_WIN32) && !defined(__ANDROID__)
    // One late answer, then the two matching tickets. No network or launcher.
    int replies[2];
    const char data[] = "social 0 ok old\nsocial 1 ok 4 1 41\nsocial 2 refused\n"
                        "social 3 ok empty 0 1 ok 0 0 0 0 0 0\n"
                        "social 4 ok ready 0 2 ok 4e6f7661 30343231 1 0 0 0\nsocial 5 ok\n";

    if (pipe(replies) != 0 || write(replies[1], data, sizeof data - 1) != sizeof data - 1
        || dup2(replies[0], STDIN_FILENO) < 0) {
        return 11;
    }
    close(replies[0]);
    close(replies[1]);
    has_signer = true;
    if (openrac_player_social("buddies\nexport", answer, sizeof answer)
        || !openrac_player_social("buddies", answer, sizeof answer)
        || std::strcmp(answer, "4 1 41") != 0
        || openrac_player_social("block 4", answer, sizeof answer)) {
        return 12;
    }
    // A launcher without a profile answers for a guest: nobody is signed in.
    if (openrac_player_signed() || !openrac_player_signed()) {
        return 13;
    }

    // Desk::account acknowledges an accepted step without a payload.
    if (!openrac_player_social("account refresh", answer, sizeof answer) || answer[0]) {
        return 14;
    }

    // A refusal over an old challenge is the clock's, one over a fresh challenge is the key's.
    const auto ask_at = [&](std::int64_t time, const char* reply) {
        const std::string text = "openrac-challenge-v1:GAME:" + std::string(64, 'b') + ":"
                                 + std::string(64, 'c') + ":" + std::to_string(time) + ":"
                                 + std::string(128, 'd');
        int line[2];
        CHECK(pipe(line) == 0 && dup2(line[0], STDIN_FILENO) >= 0);
        CHECK(write(line[1], reply, std::strlen(reply)) == ssize_t(std::strlen(reply)));
        close(line[0]);
        close(line[1]);
        return openrac_player_answer(0, text.data(), text.size(), answer, sizeof answer);
    };
    const std::int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                                 std::chrono::system_clock::now().time_since_epoch()
    )
                                 .count();
    std::int64_t ahead = 1;

    CHECK(ask_at(now, "proof\n") == OPENRAC_LOGIN_PLAYER);
    CHECK(openrac_player_failure(&ahead) == OPENRAC_LOGIN_FAILURE_NONE && ahead == 0);
    CHECK(ask_at(now, "refused\n") == OPENRAC_LOGIN_FAILED);
    CHECK(openrac_player_failure(&ahead) == OPENRAC_LOGIN_FAILURE_REFUSED);
    CHECK(ask_at(now + 600, "refused\n") == OPENRAC_LOGIN_FAILED);
    CHECK(openrac_player_failure(&ahead) == OPENRAC_LOGIN_FAILURE_CLOCK);
    CHECK(ahead <= -590 && ahead >= -600);
    CHECK(ask_at(now - 600, "refused\n") == OPENRAC_LOGIN_FAILED);
    CHECK(openrac_player_failure(&ahead) == OPENRAC_LOGIN_FAILURE_CLOCK && ahead >= 600);
    CHECK(ask_at(now, "") == OPENRAC_LOGIN_FAILED);
    CHECK(openrac_player_failure(nullptr) == OPENRAC_LOGIN_FAILURE_SILENT);

    // A guest by choice signs in without the silent launcher.
    openrac_player_guest();
    CHECK(ask_at(now, "proof\n") == OPENRAC_LOGIN_GUEST);
    CHECK(!openrac_player_signed());
#endif
    test_background_request();

    return openrac::test::result();
}
