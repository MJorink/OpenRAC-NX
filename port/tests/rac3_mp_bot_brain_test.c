/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The bot's first pad across two matches on one map. The test keeps a readable hero through
 * shutdown and follows the clock and results changes of mp_match_state_init, mp_match_update
 * and mp_match_finish. */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "mouse_cameras.h"
#include "mp_bot_link.h"
#include "mp_bot_mind.h"

/* Separate places in the test's guest memory for one map, player and connection. */
enum {
    kMap = 40,
    kMode = 0x1000,
    kSettings = 0x2000,
    kHero = 0x3000,
    kPlayer = 0x6000,
    kData = 0x7000
};

/* The settings, network clock and local hero links (seen in game code: level_main_loop_mp,
 * hero_update_state, net_set_player_attach). */
enum {
    kSettingsPointer = RAC3_MADDR(0x00241640u),
    kAttach = kSettingsPointer - 0xFF0,
    kClock = NET_BLOCK + 0x128,
    kLocal = 0x1A14,
    kHeroNet = 0x2558,
    kNetData = 4
};

/* The clock starts at the first update and results count from one (seen in game code:
 * mp_match_state_init, mp_match_finish, mp_match_update). */
enum {
    kStart = kMode + 4,
    kResults = kMode + 0x1F0,
    kLastFrame = 250
};

/* Both callers of mp_bot_play supply released buttons and centred sticks. */
enum {
    kCentre = 128,
    kAxes = 4
};

/* The test owns the game's memory until the last pad read. */
uint8_t* openrac_guest_base;

/* The loaded map can outlast the match. */
static gaddr match = kMode;

/* Each tick of play looks up the hero in the first slot. */
static unsigned hero_reads;
static int dead, raiding, avoided;

/* Returns the mode table while the test map provides one. */
gaddr rac3_mp_wide_mode(void) {
    return match;
}

/* Counts even a lookup that would find a stale hero during shutdown. */
gaddr rac3_mp_wide_hero(int slot) {
    assert(slot == 0);
    hero_reads++;
    return kHero;
}

/* Supplies a fixed seed independent of the machine's clock. */
int64_t mp_net_host_ms(void) {
    return 1;
}

/* Leaves the seed unchanged. */
const char* mp_bot_ticket(void) {
    return "";
}

/* Uses the default skill for both matches. */
enum mp_bot_skill mp_bot_skill(void) {
    return MP_BOT_NORMAL;
}

/* Returns the only bot's index. */
int mp_bot_number(void) {
    return 0;
}

/* Gives the bot a team of its own. */
int mp_bot_link_role(int* count) {
    *count = 1;
    return 0;
}

/* Keeps diagnostics off. */
int mp_net_log(void) {
    return 0;
}

/* Discards game diagnostics. */
void rac3_mp_log(const char* format, ...) {
    (void)format;
}

/* Keeps the hero alive through the rematch test. */
int openrac_rac3_mp_dead(void) {
    return dead;
}

/* Leaves the spawn at home. */
int mind_spawn_node(void) {
    return -1;
}

/* Releases the old seat without reading the vehicle. */
void mind_dismount(const char* reason) {
    assert(strcmp(reason, dead ? "death" : "end") == 0);
    mind.ride.current = 0;
}

/* Leaves the hero on foot. */
int mind_drive(void) {
    return 0;
}

/* Leaves the pad to the task. */
int mind_fight(void) {
    return 0;
}

/* Leaves the task alone on a map without bases. */
int mind_choose_raid(int nearby) {
    (void)nearby;
    return 0;
}

/* Marks the final approach for the test of deaths beside the entrance. */
int mind_raids_core(void) {
    return raiding;
}

/* Makes both a button and a stick reveal a replay of the last pad. */
void mind_goal(void) {
    mind.fire = 1;
    mind.move[0] = 1;
}

/* Starts with no enemies. */
void mind_sense_reset(void) {}

/* Starts without a route. */
void mind_goal_reset(void) {}

/* Starts out of combat. */
void mind_fight_reset(void) {}

/* Leaves the hero alone on the map. */
void mind_sense(void) {}

/* Leaves the movement straight ahead. */
void mind_weave(void) {}

/* Leaves the flags at home. */
void mind_flag_events(void) {}

/* Starts with no obstacles. */
void mp_nav_reset(void) {}

/* Ignores route preferences on flat ground. */
void mp_nav_taste(uint32_t seed) {
    (void)seed;
}

/* Leaves the floor unchanged. */
void mp_nav_grow(const float place[3]) {
    (void)place;
}

/* Counts the places a bot will avoid on its next life. */
void mp_nav_avoid(const float place[3], float radius) {
    (void)place;
    (void)radius;
    avoided++;
}

/* Allows an unobstructed view. */
int mp_nav_clear(const float from[3], const float to[3]) {
    (void)from;
    (void)to;
    return 1;
}

/* Provides solid ground at every step. */
int mp_nav_step(const float from[3], const float to[3], float fall) {
    (void)from;
    (void)to;
    (void)fall;
    return 1;
}

/* Checks both the pad and the absence of any hero lookup while resting. */
static void check_pad(int playing) {
    uint16_t buttons = UINT16_MAX;
    uint8_t analog[kAxes];
    const unsigned before = hero_reads;

    memset(analog, kCentre, sizeof analog);
    mp_bot_play(kMap, &buttons, analog);

    /* A live tick and a cached read both carry the task's input. */
    if (playing) {
        assert(mind.hero == kHero && buttons != UINT16_MAX && analog[kAxes - 1] != kCentre);
        return;
    }

    assert(hero_reads == before && !mind.hero && !mind.ride.current);
    assert(buttons == UINT16_MAX);

    /* A stale movement can survive even with every button released. */
    for (int i = 0; i < kAxes; i++) {
        assert(analog[i] == kCentre);
    }
}

/* Checks that results stop even a cached pad and the next match starts with a fresh mind. */
static void test_rematch(void) {
    GREF(gaddr, kSettingsPointer) = kSettings;
    GREF(gaddr, kAttach) = 1;
    GREF(uint8_t, kHero + kLocal) = 1;
    GREF(gaddr, kHero + kHeroNet) = kPlayer;
    GREF(gaddr, kPlayer + kNetData) = kData;

    /* Two reads in one tick must play it only once. */
    check_pad(1);
    check_pad(1);
    assert(hero_reads == 1);
    mind.ride.current = kPlayer;
    mind.object = kData;

    /* The match finishes between pad reads, before the clock advances. */
    GREF(int32_t, kResults) = 1;
    check_pad(0);
    GREF(int32_t, kClock)++;
    GREF(int32_t, kResults) = kLastFrame;
    check_pad(0);

    /* The player callback disappears before the old overlay does. */
    GREF(gaddr, kAttach) = 0;
    GREF(int32_t, kResults) = 0;
    check_pad(0);

    /* The callback alone cannot make an absent match playable. */
    match = 0;
    GREF(gaddr, kAttach) = 1;
    check_pad(0);

    /* The new controller is present before the match clock starts. */
    match = kMode;
    GREF(int32_t, kStart) = -1;
    check_pad(0);

    /* Each match must read its own hero once, even with the same map and first tick time. */
    GREF(int32_t, kClock) = 0;
    GREF(int32_t, kStart) = 0;
    check_pad(1);
    assert(hero_reads == 2 && !mind.object && mind.tick == MIND_SECOND + 1);
}

/* Checks that fire at the entrance does not block the next run through the same pad. */
static void test_raid_death(void) {
    uint16_t buttons = UINT16_MAX;
    uint8_t analog[kAxes] = {0};

    /* The hero took a hit without seeing an opponent. */
    dead = raiding = 1;
    mind.foe = -1;
    mind.hurt = mind.tick;
    GREF(int32_t, kClock)++;
    mp_bot_play(kMap, &buttons, analog);
    assert(!avoided);

    /* The same death on an ordinary errand still marks the spot. */
    dead = raiding = 0;
    GREF(int32_t, kClock)++;
    check_pad(1);
    dead = 1;
    mind.foe = -1;
    mind.hurt = mind.tick;
    GREF(int32_t, kClock)++;
    mp_bot_play(kMap, &buttons, analog);
    assert(avoided == 1);
}

/* Runs the two matches without loading the game. */
int main(void) {
    openrac_guest_base = calloc(1, GUEST_RAM_SIZE);
    assert(openrac_guest_base);
    test_rematch();
    test_raid_death();
    free(openrac_guest_base);

    return 0;
}
