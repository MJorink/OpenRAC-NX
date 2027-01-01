// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Size Matters' printing, films and sound calls (game/rac5-ntsc/host/print.c, rad.c, sound.c) in the
// game's memory, without a disc: the disc's files, Bink's mixer, the port's sound engine and the clock
// are the test's own. What is expected follows from those files' comments on the games' libraries.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "openrac/game_lib.h"
#include "openrac/guest.h"
#include "openrac/memory.h"
#include "openrac/sound_engine.h"
#include "tests/check.h"

// The functions under test, by the names the game calls them by.
// NOLINTBEGIN(readability-identifier-naming,bugprone-reserved-identifier): the game's functions keep the decompilation's names (8.1)
extern "C" {
int game_sprintf(gaddr buffer, gaddr format, ...);
int game_snprintf(gaddr buffer, unsigned int size, gaddr format, ...);

unsigned int game_RADTimerRead(void);
int game_BinkWait(gaddr film);
int game_RAD_IOPStartUp(unsigned int buffers, int command, unsigned int memory, unsigned int flags);
int game_RAD_IOPRegisterSoundCallback(gaddr record);
int game_RAD_IOPUnregisterSoundCallback(gaddr record);
int game_RAD_IOPQueueAsyncOpenFile(gaddr request);
int game_RAD_IOPQueueAsyncReadAtTop(gaddr request);
int game_RAD_IOPCloseFile(int file);
int rac5_film_open(void);

void game_snd_SetPlaybackMode(int mode);
void game_snd_StopAllSounds(void);
void game_snd_PauseSound(int sound);
void game_snd_ContinueSound(int sound);
void game_snd_SetSFXGlobalReg(int number, signed char value);
void game_snd_SetSoundVolPan(int sound, int volume, int pan);
void game_snd_SendIOPCommandNoWait(
    int command, int size, gaddr data, gaddr callback, long long argument
);
void game_snd_PlayVAGStreamByLocEx_CB(
    int left,
    int right,
    int left_offset,
    int right_offset,
    int volume,
    int pan,
    int group,
    int queue_on,
    int sub_group,
    int flags,
    int callback,
    long long argument
);
}

namespace {

constexpr gaddr kText = 0x1000;     // Where a test has text written.
constexpr gaddr kFormat = 0x2000;   // The format it is written by.
constexpr gaddr kRequest = 0x3000;  // A request to RAD's driver.
constexpr gaddr kBuffer = 0x4000;   // What it reads to.
constexpr gaddr kMixer = 0x5000;    // Bink's record of its mixer.
constexpr gaddr kFilm = 0x5100;     // A film.
constexpr gaddr kSound = 0x5200;    // Its sound.

constexpr gaddr kFilmSounds = 0x01EFC1D0;  // The first of the open sounds (rad.c).
constexpr gaddr kSoundWaiting = 0x40;      // The bytes of it to be mixed.
// How long a picture takes to the screen.
constexpr int64_t kPictureDelayNs = 20'000'000;
constexpr gaddr kMixerCode = 0x00100000;  // Code addresses the test's functions have.
constexpr gaddr kDoneCode = 0x00100010;
constexpr gaddr kAnswerCode = 0x00100020;

constexpr unsigned long long kTicksASecond = 147'456'000;  // The scheduler's clock.
constexpr int kDone = 5;                                   // A request's states.
constexpr int kFailed = 4;

// What stands behind the game while a test runs.
struct World {
    std::vector<std::uint8_t> file;   // The disc's only file.
    std::string opened;               // The name it was opened by.
    long long at = 0;                 // Where in it the next byte is read.
    bool closed = false;              // It was closed.
    int done_calls = 0;               // Calls at the end of a request.
    unsigned long long clock = 0;     // The scheduler's clock.
    int fields = 0;                   // The fields waited for.
    bool early = false;               // The film's next picture is not due.
    int mixed = 0;                    // The blocks that Bink's mixer gave.
    std::vector<std::int16_t> movie;  // The film's sound in the port's mix, not heard yet.
    double heard = 0.0;               // The second of it that is heard.
    int begun = 0;                    // The films begun and stopped there.
    int stopped = 0;
    std::vector<std::string> calls;  // What the game asked of the sound engine.
    int answer = -1;                 // What a sound call's function was told.
    long long argument = 0;
};

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): the C functions below carry no context pointer
World g_world;

// Notes a call of the sound engine with its numbers.
void note(const std::string& name, const std::vector<long long>& numbers) {
    std::string line = name;

    // Each after a space.
    for (const long long n : numbers) {
        line += ' ' + std::to_string(n);
    }

    g_world.calls.push_back(line);
}

// Bink's own mixer as the driver calls it: 256 samples of the left side, then as many of the right.
int mix(gaddr record) {
    const gaddr to = GREF(gaddr, record + 4);

    CHECK(GREF(int, record) == 1 && GREF(int, record + 8) == 1024);

    // A side each, told apart by the sign.
    for (int i = 0; i < 256; ++i) {
        GREF(std::int16_t, to + static_cast<gaddr>(i) * 2) = static_cast<std::int16_t>(i + 1);
        GREF(std::int16_t, to + 512 + static_cast<gaddr>(i) * 2) =
            static_cast<std::int16_t>(-i - 1);
    }

    ++g_world.mixed;

    return 1;
}

// The end of a request.
void done(gaddr request) {
    CHECK(request == kRequest);
    ++g_world.done_calls;
}

// The answer to a sound call.
void answer(int value, long long argument) {
    g_world.answer = value;
    g_world.argument = argument;
}

// Writes `text` to the game's memory at `at`.
void put(gaddr at, const char* text) {
    std::memcpy(G(at), text, std::strlen(text) + 1);
}

// Returns the text at `at`.
std::string text(gaddr at) {
    return static_cast<const char*>(G(at));
}

}  // namespace

// ---- What the files under test call ----

extern "C" {
unsigned long long game_GetTimerSystemTime(void) {
    return g_world.clock;
}

int game_sceGsSyncV(int) {
    ++g_world.fields;

    return 0;
}

int game_BinkWait__game(gaddr film) {
    CHECK(film == kFilm);

    return g_world.early ? 1 : 0;
}

int game_ps2fioOpen(gaddr name, int, unsigned short) {
    g_world.opened = text(name);
    g_world.at = 0;

    return g_world.file.empty() ? -1 : 3;
}

long long game_ps2fioLseek(int, long long offset, int whence) {
    // From the start, or from the end.
    g_world.at = whence == 2 ? static_cast<long long>(g_world.file.size()) + offset : offset;

    return g_world.at;
}

int game_ps2fioRead(int, gaddr to, int size) {
    const long long left = static_cast<long long>(g_world.file.size()) - g_world.at;
    const int count = static_cast<int>(std::min<long long>(left, size));

    std::memcpy(G(to), g_world.file.data() + g_world.at, static_cast<std::size_t>(count));
    // The game's driver writes the last sector whole.
    std::memset(G(to + static_cast<gaddr>(count)), 0xEE, static_cast<std::size_t>(-count & 2047));
    g_world.at += count;

    return count;
}

int game_ps2fioClose(int) {
    g_world.closed = true;

    return 0;
}

void openrac_movie_sound_begin(void) {
    ++g_world.begun;
    g_world.movie.clear();
}

size_t openrac_movie_sound_push(const int16_t* interleaved, size_t frames) {
    g_world.movie.insert(g_world.movie.end(), interleaved, interleaved + frames * 2);

    return frames;
}

size_t openrac_movie_sound_queued(void) {
    return g_world.movie.size() / 2;
}

double openrac_movie_sound_heard(int64_t ahead_ns) {
    // The answer is for the time the picture is on the screen.
    CHECK(ahead_ns == kPictureDelayNs);

    return g_world.heard;
}

int64_t openrac_game_picture_delay_ns(void) {
    return kPictureDelayNs;
}

void openrac_movie_sound_stop(void) {
    ++g_world.stopped;
}

int openrac_lib_snd_BankLoadFromIOP(int bank) {
    return bank;
}

void openrac_sound_set_playback_mode(int32_t mode) {
    note("mode", {mode});
}

void openrac_sound_stop_all(void) {
    note("stop all", {});
}

void openrac_stream_stop(uint32_t stream) {
    note("stop streams", {stream});
}

void openrac_sound_pause(uint32_t sound, int paused) {
    note("pause", {sound, paused});
}

void openrac_sound_set_global_register(int32_t number, int32_t value) {
    note("register", {number, value});
}

// Sound 7 is a stream.
int openrac_stream_live(uint32_t stream) {
    return stream == 7;
}

void openrac_stream_set_volume(uint32_t stream, int32_t volume) {
    note("stream volume", {stream, volume});
}

uint32_t openrac_sound_set_params(
    uint32_t sound, int32_t mask, int32_t volume, int32_t pan, int32_t mod, int32_t bend
) {
    note("params", {sound, mask, volume, pan, mod, bend});

    return sound;
}

int openrac_lib_snd_PlayVAGStreamTwoParts_CB(
    int right,
    int left,
    int right_offset,
    int left_offset,
    int volume,
    int pan,
    int group,
    int queue_on,
    int sub_group,
    int flags,
    int callback,
    long long argument
) {
    note(
        "stream",
        {right,
         left,
         right_offset,
         left_offset,
         volume,
         pan,
         group,
         queue_on,
         sub_group,
         flags,
         callback,
         argument}
    );

    return 0;
}
}

// NOLINTEND(readability-identifier-naming,bugprone-reserved-identifier)

namespace {

// sprintf and snprintf write what C's do, but for a text that is too long: that one is cut, and has no
// end when it just fits.
void test_texts_are_formatted() {
    put(kFormat, "%s %05d %.2f %c");
    put(kBuffer, "bolts");
    CHECK(game_sprintf(kText, kFormat, kBuffer, 42, 1.5, 'x') == 18);
    CHECK(text(kText) == "bolts 00042 1.50 x");

    put(kFormat, "%d");
    std::memset(G(kText), 'z', 8);
    CHECK(game_snprintf(kText, 4, kFormat, 123) == 3 && text(kText) == "123");
    std::memset(G(kText), 'z', 8);
    CHECK(game_snprintf(kText, 4, kFormat, 1234) == 4);
    CHECK(std::memcmp(G(kText), "1234zzzz", 8) == 0);
    std::memset(G(kText), 'z', 8);
    CHECK(game_snprintf(kText, 4, kFormat, 12'345) == -1);
    CHECK(std::memcmp(G(kText), "1234zzzz", 8) == 0);
}

// A film's file is opened by the name the game's own calls take, and its bytes come without a byte more
// than asked for.
void test_a_film_is_read() {
    g_world = {};

    // Three pieces and a bit, each byte by its place.
    for (int i = 0; i < 40'000; ++i) {
        g_world.file.push_back(static_cast<std::uint8_t>(i * 7));
    }

    std::memset(G(kRequest), 0, 0x40);
    put(kText, "cdrom0:\\VID\\LOGOS.BIK;1");
    GREF(gaddr, kRequest + 0x0C) = kText;
    GREF(gaddr, kRequest + 0x14) = kDoneCode;
    CHECK(!rac5_film_open());
    CHECK(game_RAD_IOPQueueAsyncOpenFile(kRequest) == 1 && g_world.done_calls == 1);
    CHECK(rac5_film_open());
    CHECK(g_world.opened == "cdrom0:/VID/LOGOS.BIK");
    CHECK(GREF(int, kRequest) == kDone && GREF(int, kRequest + 4) == 3);
    CHECK(GREF(int, kRequest + 8) == 40'000);

    std::memset(G(kRequest), 0, 0x40);
    std::memset(G(kBuffer), 0x55, 0x10000);
    GREF(int, kRequest + 0x08) = 100;
    GREF(int, kRequest + 0x0C) = 30'001;
    GREF(gaddr, kRequest + 0x10) = kBuffer;
    GREF(int, kRequest + 0x18) = 3;
    GREF(gaddr, kRequest + 0x1C) = kDoneCode;
    CHECK(game_RAD_IOPQueueAsyncReadAtTop(kRequest) == 1 && g_world.done_calls == 2);
    CHECK(GREF(int, kRequest) == kDone && GREF(int, kRequest + 4) == 30'001);
    CHECK(std::memcmp(G(kBuffer), g_world.file.data() + 100, 30'001) == 0);
    CHECK(GREF(std::uint8_t, kBuffer + 30'001) == 0x55);

    // No file was opened: nothing to close.
    game_RAD_IOPCloseFile(-1);
    CHECK(!g_world.closed && rac5_film_open());
    game_RAD_IOPCloseFile(3);
    CHECK(g_world.closed && !rac5_film_open());
}

// A file there is not fails its request.
void test_a_missing_film_fails() {
    g_world = {};
    std::memset(G(kRequest), 0, 0x40);
    put(kText, "cdrom0:\\VID\\NONE.BIK;1");
    GREF(gaddr, kRequest + 0x0C) = kText;
    CHECK(game_RAD_IOPQueueAsyncOpenFile(kRequest) == 1);
    CHECK(GREF(int, kRequest) == kFailed && GREF(int, kRequest + 4) == -1);
    CHECK(!rac5_film_open());
}

// Opens a film's sound, whose mixer is the test's, with `waiting` bytes decoded.
void open_film_sound(int waiting) {
    CHECK(game_RAD_IOPStartUp(4, 0, 0x100000, 0) == 1);
    std::memset(G(kMixer), 0, 0x40);
    GREF(gaddr, kMixer + 0x14) = kMixerCode;
    GREF(gaddr, kFilmSounds) = kSound;
    GREF(int, kSound + kSoundWaiting) = waiting;
    CHECK(game_RAD_IOPRegisterSoundCallback(kMixer) == 1 && GREF(int, kMixer + 0x0C) == 1);
}

// A film's sound begins when some of it is decoded, both sides in their place, and is kept ahead of
// the mix without filling it up.
void test_a_films_sound_is_mixed_ahead() {
    g_world = {};
    open_film_sound(0);
    CHECK(game_BinkWait(kFilm) == 0 && g_world.begun == 0 && g_world.mixed == 0);

    GREF(int, kSound + kSoundWaiting) = 4096;
    game_BinkWait(kFilm);
    CHECK(g_world.begun == 1 && g_world.mixed == 29);
    CHECK(openrac_movie_sound_queued() == 29u * 256);
    CHECK(g_world.movie[0] == 1 && g_world.movie[1] == -1);
    CHECK(g_world.movie[510] == 256 && g_world.movie[511] == -256);

    // Enough is there: nothing more is asked for.
    game_BinkWait(kFilm);
    CHECK(g_world.mixed == 29);

    CHECK(game_RAD_IOPUnregisterSoundCallback(kMixer) == 1 && g_world.stopped == 1);
    CHECK(GREF(int, kMixer + 0x0C) == 0);

    // Without a sound open the films' time is the game's.
    g_world.clock = kTicksASecond * 3;
    CHECK(game_RADTimerRead() == 3000);
}

// The picture waits by whole fields when it is ahead of what is heard, hurries when it is behind, and
// is left alone within the tolerance or when nothing says what is heard.
void test_the_picture_follows_the_sound() {
    g_world = {};
    open_film_sound(4096);
    game_BinkWait(kFilm);

    // A second on, and 20 ms of it not heard yet.
    g_world.clock = kTicksASecond;
    g_world.heard = 0.980;
    game_BinkWait(kFilm);
    CHECK(game_RADTimerRead() == 1000);

    // 60 ms: three fields.
    g_world.heard = 0.940;
    game_BinkWait(kFilm);
    CHECK(game_RADTimerRead() == 949);

    // Then 40 ms behind: two fields back.
    g_world.heard = 0.990;
    game_BinkWait(kFilm);
    CHECK(game_RADTimerRead() == 983);

    // A run that does not keep the game's pace.
    g_world.heard = -1.0;
    g_world.clock = kTicksASecond * 10;
    game_BinkWait(kFilm);
    CHECK(game_RADTimerRead() == 9983);

    // The next film begins with a time of its own.
    game_RAD_IOPUnregisterSoundCallback(kMixer);
    CHECK(game_RADTimerRead() == 10'000);
}

// Waiting for a picture lets a field pass.
void test_a_wait_is_a_field() {
    g_world = {};
    g_world.early = true;
    CHECK(game_BinkWait(kFilm) == 1 && g_world.fields == 1);
    g_world.early = false;
    CHECK(game_BinkWait(kFilm) == 0 && g_world.fields == 1);
}

// Each sound call gives the engine what the library's driver would have done.
void test_sound_calls_reach_the_engine() {
    g_world = {};
    game_snd_SetPlaybackMode(1);
    game_snd_StopAllSounds();
    game_snd_PauseSound(5);
    game_snd_ContinueSound(5);
    game_snd_SetSFXGlobalReg(1, -3);  // the library's first is number 1
    game_snd_SetSoundVolPan(7, 300, 90);
    game_snd_SetSoundVolPan(8, 300, 90);
    game_snd_SetSoundVolPan(8, 300, -2);
    // The first file is the left one here, and the second in the shared replacement.
    game_snd_PlayVAGStreamByLocEx_CB(11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22);

    const std::vector<std::string> expected{
        "mode 1",
        "stop all",
        "stop streams 0",
        "pause 5 1",
        "pause 5 0",
        "register 0 -3",
        "stream volume 7 300",
        "params 8 7 300 90 0 0",
        "params 8 1 300 -2 0 0",
        "stream 12 11 14 13 15 16 17 18 19 20 21 22",
    };

    CHECK(g_world.calls == expected);
}

// A command that nobody replaces is answered, so that the game does not wait for it.
void test_unknown_sound_commands_end() {
    g_world = {};
    game_snd_SendIOPCommandNoWait(0x7F, 0, 0, kAnswerCode, 99);
    CHECK(g_world.answer == 0 && g_world.argument == 99);
}

}  // namespace

// Runs each check; the exit code is 1 when any of them failed.
int main() {
    openrac::runtime::Memory::create();

    // The code addresses the records and requests name.
    const std::array<openrac_fn_entry, 3> functions{{
        {kMixerCode, reinterpret_cast<openrac_host_fn>(&mix), "mix"},
        {kDoneCode, reinterpret_cast<openrac_host_fn>(&done), "done"},
        {kAnswerCode, reinterpret_cast<openrac_host_fn>(&answer), "answer"},
    }};

    openrac_guest_register(OPENRAC_OVERLAY_EXE, functions.data(), functions.size());

    test_texts_are_formatted();
    test_a_film_is_read();
    test_a_missing_film_fails();
    test_a_films_sound_is_mixed_ahead();
    test_the_picture_follows_the_sound();
    test_a_wait_is_a_field();
    test_sound_calls_reach_the_engine();
    test_unknown_sound_commands_end();

    return openrac::test::result();
}
