// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Private launcher requests: login, cosmetic profiles and bounded social commands.
// A standalone run stays a guest, and so does a player without a profile.

#include "openrac/player_login.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <poll.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <cerrno>
#include <sys/socket.h>
#include <sys/un.h>
#endif
#endif

#include "assets/disc/checksum.h"
#include "common/c_boundary.h"
#include "common/joining_thread.h"
#include "common/log.h"
#include "common/staged_file.h"
#include "openrac/game_host.h"
#include "openrac/host_env.h"

namespace {
using openrac::assets::disc::Sha256;
using openrac::assets::disc::to_hex;

bool hex_text(std::string_view text) {
    return text.find_first_not_of("0123456789abcdefABCDEF") == std::string_view::npos;
}

// The mod install id is independent of every signing key. Keep one when started by hand too.
std::string installation() {
    if (const char* key = openrac_env_string("OPENRAC_IDENTITY_KEY")) {
        if (std::strlen(key) == 32 && hex_text(key)) {
            return key;
        }
    }
    if (!openrac_game_card_dir || !*openrac_game_card_dir) {
        return {};
    }

    const auto path = std::filesystem::path(openrac_game_card_dir) / ".openrac-install";
    std::ifstream stored(path, std::ios::binary);
    std::string id(32, '\0');
    if (stored.read(id.data(), 32) && hex_text(id)) {
        return id;
    }
    stored.close();

    auto stage = openrac::StagedFile::create(path);
    if (!stage) {
        return {};
    }
    std::random_device source;
    std::array<std::uint8_t, 16> bytes{};
    for (auto& b : bytes) {
        b = static_cast<std::uint8_t>(source());
    }
    id = to_hex(bytes);
    std::ofstream file(stage.value().path(), std::ios::binary);
    file << id;
    file.close();
    if (!file || !stage.value().publish()) {
        return {};
    }
    return id;
}

// HMAC-SHA256 with the same ASCII install key and server salt as the launcher.
std::string guest_id(std::string_view server) {
    const std::string id = installation();
    if (id.empty()) {
        return {};
    }

    std::array<std::uint8_t, 64> inner{}, outer{};
    inner.fill(0x36);
    outer.fill(0x5C);
    for (std::size_t i = 0; i < id.size(); ++i) {
        inner[i] ^= static_cast<std::uint8_t>(id[i]);
        outer[i] ^= static_cast<std::uint8_t>(id[i]);
    }
    Sha256 first;
    first.update(inner);
    first.update(server);
    Sha256 second;
    second.update(outer);
    second.update(first.finish());
    return to_hex(second.finish());
}

// Set for the launcher worker's thread, which no frame of the game waits for.
thread_local bool on_worker = false;

// Set for the rest of the run once the player goes on without a launcher that says nothing.
std::atomic<bool> g_guest = false;

// Where the launcher answers, or null for a game that has none or no longer asks it.
const char* launcher_signer() {
    return g_guest ? nullptr : openrac_env_string("OPENRAC_SIGNER");
}

// Bounds a request even if the launcher exits during login. An edit of the friends list takes the
// launcher several round trips to the hub (measured: 3.5 s to accept a request at 150 ms).
std::string reply(int fd, std::string_view ticket) {
    using namespace std::chrono;
    std::string text;
    const auto until = steady_clock::now() + seconds(on_worker ? 10 : 3);
    while (text.size() <= 8192 && steady_clock::now() < until) {
        char c = 0;
#ifdef _WIN32
        (void)fd;
        const HANDLE pipe = GetStdHandle(STD_INPUT_HANDLE);
        DWORD available = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) {
            return {};
        }
        if (!available) {
            Sleep(5);
            continue;
        }
        DWORD n = 0;
        if (!ReadFile(pipe, &c, 1, &n, nullptr) || n != 1) {
            return {};
        }
#else
        pollfd input{fd, POLLIN, 0};
        if (poll(&input, 1, 100) == 0) {
            continue;
        }
        if (!(input.revents & POLLIN) || read(fd, &c, 1) != 1) {
            return {};
        }
#endif
        if (c == '\n') {
            // A previous social read may have timed out with a response still
            // on its way. Never use it for a login or a later mutation.
            if (text.starts_with("social ") && (ticket.empty() || !text.starts_with(ticket))) {
                text.clear();
                continue;
            }
            return text;
        }
        if (c != '\r') {
            text.push_back(c);
        }
    }
    return {};
}

// One copy of a C request, transferred from the game to the pipe worker and back.
struct Request {
    void (*work)(void*);                  // Runs on the worker.
    void (*finish)(void*);                // Runs on the game thread, or null for a notification.
    std::unique_ptr<std::byte[]> record;  // All inputs and results.
};

// The launcher's single reader. Only the game thread posts requests and collects replies.
class Requests {
public:
    Requests() = default;

    // Serializes a whole request and reply, including explicit edits on the game thread.
    std::mutex& pipe() { return m_pipe; }

    // Stops after the outstanding pipe call. JoiningThread joins before the queues go away.
    ~Requests() {
        {
            std::lock_guard lock(m_mutex);
            m_stop = true;
        }

        m_changed.notify_one();
    }

    Requests(const Requests&) = delete;
    Requests& operator=(const Requests&) = delete;
    Requests(Requests&&) = delete;
    Requests& operator=(Requests&&) = delete;

    // Bounds the backlog when the launcher has stopped answering.
    [[nodiscard]] int post(Request request) {
        // Limit queued and undelivered requests when the launcher stops answering.
        constexpr std::size_t kLimit = 32;

        // Games using only the synchronous interface need no thread.
        if (!m_thread) {
            m_thread.emplace([this] { run(); });
        }

        {
            std::lock_guard lock(m_mutex);

            // A stalled launcher must not consume unbounded memory.
            if (m_waiting.size() + m_ready.size() >= kLimit) {
                return 0;
            }

            m_waiting.push_back(std::move(request));
        }

        m_changed.notify_one();
        return 1;
    }

    // Runs callbacks outside the lock. A callback may post the next request.
    void pump() {
        std::unique_lock lock(m_mutex);

        // Most ticks need neither an allocation nor a callback.
        if (m_ready.empty()) {
            return;
        }

        std::list<Request> ready;
        ready.splice(ready.end(), m_ready);
        lock.unlock();

        // Deliver in order, including replies to a login the player has since cancelled.
        for (const Request& request : ready) {
            request.finish(request.record.get());
        }
    }

private:
    // Sleeps between requests. Only the worker touches a record while it is in flight.
    void run() {
        std::list<Request> active;

        on_worker = true;

        // Stop before picking up another request at shutdown.
        for (;;) {
            {
                std::unique_lock lock(m_mutex);
                m_changed.wait(lock, [this] { return m_stop || !m_waiting.empty(); });

                // The game no longer needs replies.
                if (m_stop) {
                    return;
                }

                active.splice(active.end(), m_waiting, m_waiting.begin());
            }

            const Request& request = active.front();
            // Leave the caller's failure defaults intact if a library throws.
            openrac::c_boundary::call("launcher worker", [&] {
                request.work(request.record.get());
            });

            // Notifications have no game state to update.
            if (request.finish) {
                std::lock_guard lock(m_mutex);
                m_ready.splice(m_ready.end(), active);
            } else {
                active.clear();
            }
        }
    }

    std::mutex m_pipe;                  // Guards the launcher's input and output as a pair.
    std::mutex m_mutex;                 // Guards both queues and the stop flag.
    std::condition_variable m_changed;  // Wakes the worker for work or shutdown.
    std::list<Request> m_waiting;       // Work in submission order.
    std::list<Request> m_ready;         // Completed requests.
    bool m_stop = false;                // Set only at shutdown.
    std::optional<openrac::JoiningThread> m_thread;  // Destroyed first.
};

// The inherited pipe has one owner. Join its worker before the game's card path goes away.
Requests& requests() {
    static Requests owner;
    return owner;
}

#ifdef __ANDROID__
// Logs when the launcher stops or starts answering, not every request. The pipe's lock is held.
void tell_launcher(const char* problem, int error) {
    static std::string last = "unknown";

    // Polls repeat several times a second.
    if (last == problem) {
        return;
    }

    last = problem;

    // An empty problem is an answer.
    if (last.empty()) {
        openrac::log::info("online: the launcher answers");
    } else {
        openrac::log::warn("online: the launcher does not answer: {} (errno {})", last, error);
    }
}
#endif

// Sends one line and reads its matching reply from the launcher.
std::string ask(const char* signer, const std::string& request, std::string_view ticket = {}) {
    // A reply without a ticket belongs to exactly one request, even across a cancelled login.
    std::lock_guard lock(requests().pipe());

#ifdef __ANDROID__
    // The app gives its :game process a socket in its private directory.
    sockaddr_un address{};
    if (std::strlen(signer) >= sizeof address.sun_path || signer[0] != '/') {
        tell_launcher("bad socket path", 0);
        return {};
    }
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, signer, std::strlen(signer) + 1);
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd == -1) {
        return {};
    }
    std::string answer;
    if (connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0) {
        tell_launcher("no connection", errno);
    } else if (send(fd, request.data(), request.size(), MSG_NOSIGNAL)
               != static_cast<ssize_t>(request.size())) {
        tell_launcher("cannot send", errno);
    } else {
        answer = reply(fd, ticket);
        tell_launcher(answer.empty() ? "no reply" : "", 0);
    }
    close(fd);
    return answer;
#else
    if (std::strcmp(signer, "pipe") != 0) {
        return {};
    }
    if (std::fwrite(request.data(), 1, request.size(), stderr) != request.size()
        || std::fflush(stderr) != 0) {
        return {};
    }
    return reply(0, ticket);
#endif
}

// The launcher signs a challenge only when its time is this close to the device's
// (Device::answer in launcher/core/src/player/mod.rs).
constexpr std::int64_t kFreshSeconds = 60;

// What openrac_player_failure tells. The worker that asks also reads it.
struct Failure {
    openrac_login_failure why = OPENRAC_LOGIN_FAILURE_NONE;
    std::int64_t ahead = 0;  // Seconds, only after the launcher refused.
};

thread_local Failure g_failure;

openrac_login_result failed(openrac_login_failure why) {
    g_failure = {why, 0};
    return OPENRAC_LOGIN_FAILED;
}

// The launcher says only that it refused. The challenge's own time tells a wrong clock apart.
openrac_login_result refused(std::string_view time) {
    using namespace std::chrono;
    std::int64_t server = 0;

    const auto [end, error] = std::from_chars(time.data(), time.data() + time.size(), server);

    if (error != std::errc{} || end != time.data() + time.size()) {
        return failed(OPENRAC_LOGIN_FAILURE_CHALLENGE);
    }

    const std::int64_t ahead =
        duration_cast<seconds>(system_clock::now().time_since_epoch()).count() - server;
    const bool fresh = ahead >= -kFreshSeconds && ahead <= kFreshSeconds;

    g_failure = {fresh ? OPENRAC_LOGIN_FAILURE_REFUSED : OPENRAC_LOGIN_FAILURE_CLOCK, ahead};

    return OPENRAC_LOGIN_FAILED;
}

}  // namespace

extern "C" int openrac_player_post(
    void (*work)(void*), void (*finish)(void*), const void* record, size_t size
) {
    return openrac::c_boundary::call("launcher request", 0, [&] {
        auto copy = std::make_unique<std::byte[]>(size);
        std::memcpy(copy.get(), record, size);
        return requests().post({work, finish, std::move(copy)});
    });
}

extern "C" void openrac_player_pump(void) {
    openrac::c_boundary::call("launcher replies", [] { requests().pump(); });
}

// A game name travels as hex. Never pass newlines or arbitrary server data to the signer.
extern "C" int openrac_player_social(const char* command, char* answer, size_t capacity) {
    const char* signer = launcher_signer();
    if (!signer || !command || !answer || !capacity) {
        return 0;
    }
    const std::string_view text(command);
    if (text.empty() || text.size() > 1200
        || text.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ")
               != std::string_view::npos) {
        return 0;
    }
    static std::atomic<unsigned> serial;
    const std::string ticket = std::to_string(++serial) + " ";
    const std::string prefix = "social " + ticket;
    const auto response =
        ask(signer, "openrac-sign SOCIAL " + ticket + std::string(text) + "\n", prefix);

    // The desk acknowledges a step before it has a result.
    if (text.starts_with("account ") && response == prefix + "ok") {
        answer[0] = 0;
        return 1;
    }

    const std::size_t offset = prefix.size() + 3;
    if (!response.starts_with(prefix + "ok ") || response.size() - offset >= capacity) {
        return 0;
    }
    std::memcpy(answer, response.c_str() + offset, response.size() - offset + 1);
    return 1;
}

extern "C" void openrac_player_guest(void) {
    g_guest = true;
}

extern "C" int openrac_player_signed(void) {
    char state[512];
    if (!openrac_player_social("account state", state, sizeof state)) {
        return 0;
    }
    const std::string_view text(state);
    return text.starts_with("ready ") || text.starts_with("unnamed ");
}

extern "C" void openrac_player_conflict(void) {
    if (const char* signer = launcher_signer()) {
        (void)ask(signer, "openrac-sign CONFLICT GAME\n");
    }
}

extern "C" openrac_login_result openrac_player_answer(
    int hub, const char* challenge, size_t length, char* answer, size_t capacity
) {
    g_failure = {};

    if (!challenge || !answer || length > 340 || capacity == 0) {
        return failed(OPENRAC_LOGIN_FAILURE_CHALLENGE);
    }

    const std::string_view text(challenge, length);
    const std::string role = hub ? "HUB" : "GAME";
    const std::string prefix = "openrac-challenge-v1:" + role + ":";

    // No server text can add another line to the private request.
    if (!text.starts_with(prefix) || text.size() < prefix.size() + 64 + 1 + 64 + 1 + 1 + 1 + 128) {
        return failed(OPENRAC_LOGIN_FAILURE_CHALLENGE);
    }

    const auto fields = text.substr(prefix.size());

    if (fields[64] != ':' || fields[129] != ':' || fields[fields.size() - 129] != ':'
        || !hex_text(fields.substr(0, 64)) || !hex_text(fields.substr(65, 64))
        || !hex_text(fields.substr(fields.size() - 128))
        || fields.substr(130, fields.size() - 259).find_first_not_of("0123456789")
               != std::string_view::npos) {
        return failed(OPENRAC_LOGIN_FAILURE_CHALLENGE);
    }

    const char* signer = launcher_signer();
    std::string value =
        signer ? ask(signer, "openrac-sign " + role + " " + std::string(text) + "\n") : "guest";
    const bool guest = value == "guest";

    if (guest) {
        value = guest_id(fields.substr(0, 64));
    }

    if (value == "refused") {
        return refused(fields.substr(130, fields.size() - 259));
    }

    if (value.empty() || value.size() >= capacity) {
        return failed(guest ? OPENRAC_LOGIN_FAILURE_GUEST : OPENRAC_LOGIN_FAILURE_SILENT);
    }

    std::memcpy(answer, value.c_str(), value.size() + 1);

    return guest ? OPENRAC_LOGIN_GUEST : OPENRAC_LOGIN_PLAYER;
}

extern "C" openrac_login_failure openrac_player_failure(int64_t* ahead) {
    if (ahead) {
        *ahead = g_failure.ahead;
    }

    return g_failure.why;
}

// Only fixed-length hex crosses the private pipe. The game never receives a decryption key.
extern "C" int openrac_player_career(uint8_t* bytes, int write) {
    const char* signer = launcher_signer();
    if (!signer || !bytes) {
        return -1;
    }
    const std::string body = write ? to_hex({bytes, 256}) : "read";
    const std::string text = ask(signer, "openrac-sign CAREER " + body + "\n");
    if (write) {
        return text == "saved" ? 1 : -1;
    }
    if (text == "empty") {
        return 0;
    }
    constexpr std::string_view digits = "0123456789abcdef";
    if (text.size() != 512 || text.find_first_not_of(digits) != std::string::npos) {
        return -1;
    }
    for (size_t i = 0; i < 256; ++i) {
        bytes[i] =
            static_cast<uint8_t>(16 * digits.find(text[2 * i]) + digits.find(text[2 * i + 1]));
    }
    return 1;
}

// A digest of the entire envelope names the file. No server string can select a path.
// The indexer verifies the signature and issuer history on every submission.
extern "C" int openrac_player_result(const uint8_t* data, size_t size) {
    if (!openrac_game_card_dir || !*openrac_game_card_dir || !data || size <= 64 || size > 2048) {
        return 0;
    }
    Sha256 digest;
    digest.update({data, size});
    const auto path = std::filesystem::path(openrac_game_card_dir) / "results"
                      / (to_hex(digest.finish()) + ".signed");
    auto stage = openrac::StagedFile::create(path);
    if (!stage) {
        return 0;
    }
    std::ofstream file(stage.value().path(), std::ios::binary);
    file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    file.close();
    return file && stage.value().publish();
}
