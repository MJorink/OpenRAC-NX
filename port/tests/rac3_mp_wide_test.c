/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Exercises mp_wide.c and the objective packet checks against guest memory without loading
 * the game. Expected layouts come from MP_ROOMS.md sections 4 and 5. */
#include <rac3_version.h>
#include <stdarg.h>
#include <stdlib.h>

#include "../game/rac3-pal/host/mp_map_tables.c"
#include "../game/rac3-pal/host/mp_validate.c"
#include "../game/rac3-pal/host/mp_wide.c"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "%d: %s\n", __LINE__, #condition);                                     \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

static uint8_t memory[GUEST_RAM_SIZE];
uint8_t* openrac_guest_base = memory;
static int overlay = 40;

/* The channel 12 validator needs only the room width. Other channels have no peers or claims. */
struct net_room_state room;
struct net_dme_state dme;
net_link srv;

int mp_net_match_locked(void) {
    return 0;
}

int rac3_room_after_match(void) {
    return 0;
}

member* mp_net_room_member_at(int index) {
    (void)index;
    return NULL;
}

int rac3_mp_hits_valid(const uint8_t* body, size_t length) {
    (void)body;
    (void)length;
    return 0;
}

/* Put the guest statics above all the game's tables in this small address space. */
gaddr openrac_guest_static(uint32_t bytes) {
    static gaddr next = 0x1000000;
    const gaddr data = next;

    next += (bytes + 15) & ~15u;
    CHECK(next < sizeof memory);

    return data;
}

gaddr openrac_guest_sp;

gaddr openrac_guest_frame(uint32_t size) {
    openrac_guest_sp -= size;
    return openrac_guest_sp;
}

/* Every program has level 39's addresses here. */
gaddr openrac_relocate_level_data(int from, gaddr address) {
    (void)from;
    return address;
}

/* Allow a test to replay a load of the exact same map. */
int openrac_game_loaded_overlay(void) {
    return overlay;
}

static int trace;
static int log_count;
static char last_log[160];

/* Capture membership changes under the game's logging switch. */
const char* openrac_env_string(const char* name) {
    return trace && !strcmp(name, "OPENRAC_RAC3_NET_LOG") ? "1" : NULL;
}

void rac3_mp_log(const char* format, ...) {
    va_list args;

    va_start(args, format);
    vsnprintf(last_log, sizeof last_log, format, args);
    va_end(args);
    log_count++;
}

/* Replay func_00199050 including the backwards pointer step across slot 8. */
static void check_leave(int slots) {
    const gaddr table = wide_base(WIDE_NET_PLAYERS);
    const uint32_t stride = 0xC70;
    const gaddr after = table + WIDE_GAME * stride + 4;
    gaddr cursor = table + rac3_mp_wide_span(0x5714);

    GREF(int, after) = 123;

    for (int i = rac3_mp_wide_bound(7); i >= 0; i--, cursor -= stride) {
        CHECK(cursor == table + i * stride + 4);
        const gaddr field = rac3_mp_wide_address(cursor, WIDE_NET_PLAYERS);

        CHECK(field == (i < 8 ? cursor : wide_ext[WIDE_NET_PLAYERS] + (i - 8) * stride + 4));
        GREF(int, field) = 0;
    }

    CHECK(cursor == table + 4 - stride);
    CHECK(GREF(int, after) == 123);
    CHECK(rac3_mp_wide_span(0x6380) == slots * (int)stride);
}

/* A reconnect, a same-map reload and a return to the results screen reset different tables. */
static void check_resets(void) {
    const gaddr request = wide_extension(WIDE_NET_SLOT_REQUESTS);
    const gaddr player = wide_extension(WIDE_NET_PLAYERS);
    const gaddr score = rac3_mp_wide_results(RES_SCORE, 8);
    const gaddr table = wide_base(WIDE_MAP_PLAYERS);
    const gaddr hero = rac3_mp_wide_address(table + 8 * 4, WIDE_MAP_PLAYERS);

    CHECK(GREF(int, request) == -1 && GREF(int, player) == -1);
    GREF(int, request) = 3;
    GREF(int, player) = 4;
    rac3_mp_wide_reset();
    CHECK(GREF(int, request) == -1 && GREF(int, player) == -1);

    GREF(int, score) = 1;
    GREF(int, hero) = 2;
    /* A call into an imported class borrows another overlay. It is the
     * same match, even if the update reads a relocated player table. */
    const int banks = rac3_mp_wide_banks;

    overlay = 41;
    rac3_mp_wide_foreign_overlay(overlay);
    CHECK(wide_base(WIDE_MAP_PLAYERS) != table);
    CHECK(rac3_mp_wide_banks == banks && GREF(int, hero) == 2);
    overlay = 40;
    rac3_mp_wide_foreign_overlay(overlay);
    CHECK(wide_base(WIDE_MAP_PLAYERS) == table);
    CHECK(rac3_mp_wide_banks == banks && GREF(int, hero) == 2);
    rac3_mp_wide_program_reset(overlay);
    CHECK(!GREF(int, score) && !GREF(int, hero));
    GREF(int, hero) = 2;
    overlay = -1;
    CHECK(!wide_base(WIDE_MAP_PLAYERS));
    overlay = 40;
    CHECK(wide_base(WIDE_MAP_PLAYERS) == table && !GREF(int, hero));
    GREF(int, score) = 3;
    overlay = 39;
    rac3_mp_wide_program_reset(overlay);
    CHECK(GREF(int, score) == 3);
}

/* Check the exact first, last and next row addresses used by the map code. */
static void check_rows(void) {
    const gaddr visible = rac3_mp_wide_address(0x1000, WIDE_VISIBILITY);
    const gaddr second = visible + rac3_mp_wide_address(8, WIDE_VISIBILITY_ROW);

    CHECK(second == visible + WIDE_MAX);
    CHECK(rac3_mp_wide_address(15, WIDE_SLOT_PHASE) == 7);
    CHECK(rac3_mp_wide_span(0x380) == (wide_slots - 1) * 0x80);
    CHECK(rac3_mp_wide_span(0xAB) == 0xA4 + wide_slots - 1);
    CHECK(rac3_mp_wide_span(0xE0) == wide_slots * 0x1C);
    GREF(uint8_t, visible + 8) = 1;
    CHECK(GREF(uint8_t, second) == 0);

    for (uint32_t slot = 0; slot < WIDE_MAX; slot++) {
        const gaddr bank = rac3_mp_wide_rowptr(SENS_TABLES + slot * 4);

        for (uint32_t row = 0; row < 3; row++) {
            CHECK(bank + row * 32 == SENS_TABLES + rac3_mp_wide_rowoff(slot * 4, row * 32));
        }

        GREF(int, bank) = (int)slot;
    }

    for (uint32_t slot = 0; slot < WIDE_MAX; slot++) {
        CHECK(GREF(uint32_t, rac3_mp_wide_rowptr(SENS_TABLES + slot * 4)) == slot);
    }
}

/* The room the checks run in: the largest the game's four bits hold, and the largest there is. */
static int room_size = 16;

/* The local console leads its list and a removal moves the last entry.
 * Numeric successor selection has to agree between those different orders. */
static void check_owners(void) {
    const gaddr list = wide_base(WIDE_NET_CLIENT_BY_SLOT);
    const int clients[] = {9, 3, 2, 1, 4, 5, 6, 0, 8};

    wide_slots = room_size;

    for (int i = 0; i < 9; i++) {
        const gaddr at = rac3_mp_wide_address(list + 4 * i, WIDE_NET_CLIENT_BY_SLOT);

        GREF(int, at) = clients[i];
    }

    GREF(int, NET_CLIENT_COUNT) = 9;
    CHECK(rac3_mp_wide_address(8, WIDE_OWNER_NEXT) == 8);
    CHECK(rac3_mp_wide_address(room_size, WIDE_OWNER_NEXT) == 0);
    GREF(int, NET_CLIENT_COUNT) = 8;
    CHECK(rac3_mp_wide_address(8, WIDE_OWNER_NEXT) == 9);
    CHECK(sync_turn(7) == 9);
    CHECK(rac3_mp_wide_address(0, WIDE_OWNER_NEXT) == 0);
    GREF(int, NET_CLIENT_COUNT) = 7;
    CHECK(rac3_mp_wide_address(0, WIDE_OWNER_NEXT) == 1);
    trace = 1;
    CHECK(rac3_mp_wide_address(9, WIDE_MEMBER_JOIN) == 9);
    CHECK(strstr(last_log, "wide join client=9 position=7 clients=8"));
    trace = 0;
    GREF(int, NET_CLIENT_COUNT) = 0;
    CHECK(rac3_mp_wide_address(1, WIDE_OWNER_NEXT) == 0);
    CHECK(rac3_mp_wide_address(0, WIDE_OWNER_NEXT) == UINT32_MAX);
}

/* func_L40_0053F7F0 asks the election again for every moby on every frame: one line for each
 * departed owner's answer, and again only once the live clients change. */
static void check_election_log(void) {
    const gaddr list = wide_base(WIDE_NET_CLIENT_BY_SLOT);

    wide_slots = room_size;
    GREF(int, list) = 1;
    GREF(int, list + 4) = 9;
    GREF(int, NET_CLIENT_COUNT) = 2;
    GREF(int, NET_LOCAL_CLIENT) = 1;
    trace = 1;
    log_count = 0;

    for (int frame = 0; frame < 30; frame++) {
        CHECK(rac3_mp_wide_address(1, WIDE_OWNER_NEXT) == 1);
        CHECK(rac3_mp_wide_address(3, WIDE_OWNER_NEXT) == 9);
    }

    CHECK(log_count == 2);
    CHECK(strstr(last_log, "wide election owner=2 next=9 local=1 clients=2"));
    GREF(int, NET_CLIENT_COUNT) = 1;

    for (int frame = 0; frame < 30; frame++) {
        CHECK(rac3_mp_wide_address(3, WIDE_OWNER_NEXT) == 1);
    }

    CHECK(log_count == 3);
    CHECK(strstr(last_log, "wide election owner=2 next=1 local=1 clients=1"));
    rac3_mp_wide_program_reset(overlay);
    log_count = 0;
    CHECK(rac3_mp_wide_address(3, WIDE_OWNER_NEXT) == 1);
    CHECK(log_count == 1);
    trace = 0;
    GREF(int, NET_CLIENT_COUNT) = 0;
}

/* Every program of either disc has every table, and its entries past the game's go to the port's. */
static void check_programs(void) {
    const int before = overlay;

    for (overlay = PROGRAM_FIRST; overlay <= PROGRAM_LAST; overlay++) {
        rac3_mp_wide_program_reset(overlay);

        for (int t = 0; t < WIDE_TABLE_COUNT; t++) {
            const int where = wide_table[t].where;

            if (where != IN_PLAYERS && where != IN_MODE && where != IN_PROG) {
                continue;
            }

            const uint32_t base = wide_base(t), stride = wide_table[t].stride;

            CHECK(base != 0);
            CHECK(
                rac3_mp_wide_address(base + (wide_native(t) - 1) * stride, t)
                == base + (wide_native(t) - 1) * stride
            );
            CHECK(rac3_mp_wide_address(base + wide_native(t) * stride, t) == wide_extension(t));
        }
    }

    overlay = before;
    rac3_mp_wide_program_reset(overlay);
}

/* The players' shadow directions: the game's own in a room of eight, all the port's in a wider one,
 * where hero_shadow_update_mp's table (the program's D_L39_002935E0) goes whole. */
static void check_shadow_directions(void) {
    int slots = -1;

    rac3_mp_wide_set_slots(8);
    CHECK(rac3_mp_wide_shadow_directions(&slots) == NULL && slots == 0);
    rac3_mp_wide_set_slots(24);

    const float* own = rac3_mp_wide_shadow_directions(&slots);

    CHECK(slots == 24);
    CHECK(own == (const float*)G(rac3_mp_wide_address(0x002935E0u, WIDE_SLOT_VECTOR)));
}

/* A match that plays on offline (func_L39_005FBF18) keeps a local player of slot 9: its NetPlayer,
 * profile byte and settings, and the room's width until a program other than level 39 loads. */
static void check_offline(void) {
    const gaddr object = openrac_guest_static(rac3_mp_wide_object_storage());

    const gaddr player = rac3_mp_wide_address(
        wide_base(WIDE_NET_PLAYERS) + 9 * wide_table[WIDE_NET_PLAYERS].stride, WIDE_NET_PLAYERS
    );
    const gaddr mode = rac3_mp_wide_address(wide_base(WIDE_PLY_MODE) + 9, WIDE_PLY_MODE);

    const gaddr request =
        rac3_mp_wide_address(wide_base(WIDE_NET_SLOT_REQUESTS) + 9 * 4, WIDE_NET_SLOT_REQUESTS);

    overlay = 40;
    rac3_mp_wide_program_reset(overlay);
    rac3_mp_wide_set_slots(16);

    if (!GREF(gaddr, GS_POINTER)) {
        GREF(gaddr, GS_POINTER) = openrac_guest_static(0x1A4);
    }

    rac3_mp_wide_object_clear(object);
    rac3_mp_wide_object(object);
    strcpy((char*)G(rac3_mp_wide_settings(SETTINGS_NAME, 9)), "nine");
    GREF(int16_t, rac3_mp_wide_settings(SETTINGS_CLIENT, 9)) = 9;
    GREF(int, player) = 9;
    GREF(uint8_t, mode) = 3;
    GREF(int, request) = 5;

    /* The copy, the leave callbacks clearing a departed slot in it, the object's destruction. */
    rac3_mp_wide_keep_settings();
    CHECK(wide_object == kept_object && kept_object != object);
    GREF(int16_t, rac3_mp_wide_settings(SETTINGS_CLIENT, 10)) = -1;
    rac3_mp_wide_object_clear(object);
    rac3_mp_wide_object(0);
    rac3_mp_wide_play_offline();

    CHECK(rac3_mp_wide_offline() && rac3_mp_wide_slots() == 16);
    CHECK(GREF(int, player) == 9 && GREF(uint8_t, mode) == 3 && GREF(int, request) == -1);
    CHECK(rac3_mp_wide_settings(SETTINGS_NAME, 9) == kept_object + 16);
    CHECK(!strcmp((const char*)G(rac3_mp_wide_settings(SETTINGS_NAME, 9)), "nine"));
    CHECK(GREF(int16_t, rac3_mp_wide_settings(SETTINGS_CLIENT, 9)) == 9);

    /* The match's end loads level 39 for the results; the next program ends the hold. */
    overlay = 39;
    rac3_mp_wide_program_reset(overlay);
    CHECK(rac3_mp_wide_offline() && rac3_mp_wide_slots() == 16);
    overlay = 40;
    rac3_mp_wide_program_reset(overlay);
    CHECK(!rac3_mp_wide_offline() && rac3_mp_wide_slots() == 8 && wide_object == 0);

    /* A new room or session ends it too, without touching the new room's width. A teardown
     * that copied nothing never brings back an earlier match's copy. */
    rac3_mp_wide_set_slots(16);
    rac3_mp_wide_object(object);
    rac3_mp_wide_keep_settings();
    rac3_mp_wide_object(0);
    rac3_mp_wide_play_offline();
    CHECK(rac3_mp_wide_offline() && wide_object == kept_object);
    rac3_mp_wide_set_slots(12);
    CHECK(!rac3_mp_wide_offline() && rac3_mp_wide_slots() == 12 && wide_object == 0);
    rac3_mp_wide_set_slots(16);
    rac3_mp_wide_play_offline();
    CHECK(rac3_mp_wide_offline() && wide_object == 0);
    rac3_mp_wide_reset();
    CHECK(!rac3_mp_wide_offline() && rac3_mp_wide_slots() == 16 && GREF(int, player) == -1);

    /* A room of eight has nothing past slot 7 to hold. */
    rac3_mp_wide_set_slots(8);
    rac3_mp_wide_play_offline();
    CHECK(!rac3_mp_wide_offline());
}

/* The game's allocator, func_L39_006629F8: the free list's head goes to the active list's. */
static gaddr take_event(void) {
    const gaddr event = GREF(gaddr, EVENT_FREE);

    GREF(gaddr, EVENT_FREE) = GREF(gaddr, event + EVENT_NEXT);
    GREF(gaddr, event + EVENT_NEXT) = GREF(gaddr, EVENT_ACTIVE);
    GREF(gaddr, EVENT_ACTIVE) = event;

    return event;
}

/* Deliver equal low bits in reverse order, including a locally queued event. */
static void check_events(void) {
    const gaddr a = openrac_guest_static(0x5C);
    const gaddr b = openrac_guest_static(0x5C);
    const gaddr c = openrac_guest_static(0x5C);

    GREF(int, NET_LOCAL_CLIENT) = 15;
    rac3_mp_wide_address(8, WIDE_EVENT_SENDER);
    rac3_mp_wide_address(a, WIDE_EVENT_RECEIVE);
    rac3_mp_wide_address(0, WIDE_EVENT_SENDER);
    rac3_mp_wide_address(b, WIDE_EVENT_RECEIVE);
    rac3_mp_wide_address(c, WIDE_EVENT_LOCAL);
    rac3_mp_wide_address(c, WIDE_EVENT_DISPATCH);
    CHECK(rac3_mp_wide_address(7, WIDE_EVENT_CLIENT) == 15);
    rac3_mp_wide_address(b, WIDE_EVENT_DISPATCH);
    CHECK(rac3_mp_wide_address(0, WIDE_EVENT_CLIENT) == 0);
    rac3_mp_wide_address(a, WIDE_EVENT_DISPATCH);
    CHECK(rac3_mp_wide_address(0, WIDE_EVENT_CLIENT) == 8);
    CHECK(rac3_mp_wide_address(0, WIDE_EVENT_CLIENT_WORD) == 32);

    /* The allocator never finds an empty list: the port adds records as the last one goes. */
    int more = 0;

    more_given = -1;
    GREF(gaddr, EVENT_FREE) = a;
    rac3_mp_wide_address(c, WIDE_EVENT_LOCAL);
    CHECK(GREF(gaddr, EVENT_FREE) == a);
    GREF(gaddr, EVENT_FREE) = 0;
    rac3_mp_wide_address(c, WIDE_EVENT_LOCAL);

    for (gaddr r = GREF(gaddr, EVENT_FREE); r != 0; r = GREF(gaddr, r + EVENT_NEXT)) {
        more++;
    }

    CHECK(more == (int)EVENT_MORE);

    /* With those gone too the writer gets a record on no list, again and again; one that is freed is
     * used first. */
    const gaddr spare = more_records + EVENT_MORE * EVENT_RECORD;

    GREF(gaddr, EVENT_ACTIVE) = b;
    GREF(gaddr, b + EVENT_NEXT) = 0;
    GREF(gaddr, EVENT_FREE) = 0;
    rac3_mp_wide_address(b, WIDE_EVENT_LOCAL);

    for (int i = 0; i < 3; i++) {
        CHECK(take_event() == spare);
        rac3_mp_wide_address(spare, WIDE_EVENT_LOCAL);
        CHECK(GREF(gaddr, EVENT_ACTIVE) == b && GREF(gaddr, b + EVENT_NEXT) == 0);
        CHECK(events_refused == i + 1);
    }

    GREF(gaddr, a + EVENT_NEXT) = GREF(gaddr, EVENT_FREE);
    GREF(gaddr, EVENT_FREE) = a;
    CHECK(take_event() == a);
    rac3_mp_wide_address(a, WIDE_EVENT_LOCAL);
    CHECK(GREF(gaddr, EVENT_ACTIVE) == a && GREF(gaddr, EVENT_FREE) == spare);
}

/* Slots 0 and 8 must be separate in all three parallel tables. */
static void check_sync(void) {
    const gaddr vars = openrac_guest_static(0xB8);
    const gaddr frame = openrac_guest_static(16);

    GREF(uint32_t, frame + 8) = 0x11223344;
    rac3_mp_wide_address(frame, WIDE_PRESENCE_START);
    const gaddr cell = rac3_mp_wide_address(frame + 8, WIDE_PRESENCE);

    GREF(uint8_t, cell) = 1;
    CHECK(GREF(uint32_t, frame + 8) == 0x11223344);
    rac3_mp_wide_address(frame, WIDE_PRESENCE_START);
    CHECK(!GREF(uint8_t, cell));

    rac3_mp_wide_address(vars, WIDE_SYNC_START);
    const gaddr word = rac3_mp_wide_address(vars + 0x30 + 8 * 4, WIDE_SYNC_VALUES);
    const gaddr flag = rac3_mp_wide_address(vars + 0x50 + 8, WIDE_SYNC_FLAGS);
    const gaddr first = rac3_mp_wide_address(vars + 0x58, WIDE_SYNC_ENTRIES);
    const gaddr entry = rac3_mp_wide_address(vars + 8 * 12, WIDE_SYNC_ENTRIES) + 0x58;

    CHECK(first + 8 * 12 == entry);
    GREF(uint32_t, word) = 5;
    GREF(uint8_t, flag) = 1;
    GREF(uint32_t, entry) = 9;
    CHECK(!GREF(uint32_t, first));
    rac3_mp_wide_address(vars, WIDE_SYNC_CLEAR);
    CHECK(!GREF(uint32_t, word) && !GREF(uint8_t, flag));
    CHECK(GREF(uint32_t, entry) == 9);
    rac3_mp_wide_address(vars, WIDE_SYNC_START);
    CHECK(!GREF(uint32_t, entry));
}

/* Reproduce the update order for two push mobys, then reuse the first pVar. */
static void check_push(void) {
    const gaddr a = openrac_guest_static(PUSH_BYTES);
    const gaddr b = openrac_guest_static(PUSH_BYTES);

    GREF(int, a + 0x110) = -1;
    GREF(int, a + 0x130) = 3;
    rac3_mp_wide_address(a, WIDE_PUSH_CREATE);
    rac3_mp_wide_address(b, WIDE_PUSH_CREATE);
    rac3_mp_wide_address(a, WIDE_PUSH_VARS);
    gaddr vars = a;

    for (int i = 0; i < wide_slots; i++) {
        const uint32_t word = rac3_mp_wide_address(4 * i, WIDE_PUSH_INDEX);

        vars = rac3_mp_wide_address(vars, WIDE_PUSH_BANK);
        CHECK(word == 4 * rac3_mp_wide_address(i, WIDE_SLOT_PHASE));

        if (i == 8) {
            CHECK(vars != a && GREF(int, vars + 0x110) == -1 && GREF(int, vars + 0x130) == 3);
        }

        GREF(int, vars + word + 0x190) = i + 1;
    }

    CHECK(GREF(int, a + 0x190) == 1 && GREF(int, vars + 0x190) == room_size - 7);
    rac3_mp_wide_address(b, WIDE_PUSH_VARS);
    CHECK(!GREF(int, push_data + 0x190));
    rac3_mp_wide_address(a, WIDE_PUSH_CREATE);
    CHECK(!GREF(int, vars + 0x190));
}

/* The ninth timer would overwrite the count, even in a narrow room with churn. */
static void check_departures(void) {
    const gaddr count = 0x24CFA0;
    const gaddr timers = count - 32;
    const gaddr messages = wide_program[0].mode + 0x218;

    GREF(int, count + 4) = 27;

    for (int i = 0; i < 9; i++) {
        const gaddr mapped = rac3_mp_wide_address(count, WIDE_DEPARTURE_COUNT);
        const int index = GREF(int, mapped)++;

        CHECK(index >= 0 && index < 8);
        GREF(int, timers + index * 4) = i == 3 ? 1 : 100 + i;
        GREF(int, messages + index * 0x30) = i;
    }

    CHECK(GREF(int, count) == 8 && GREF(int, count + 4) == 27);
    CHECK(GREF(int, messages + 3 * 0x30) == 7 && GREF(int, timers + 3 * 4) == 107);
    CHECK(GREF(int, messages + 7 * 0x30) == 8);
}

/* A pair of queued channel 17 requests, separated by a hole. */
static void check_release(void) {
    const gaddr request = wide_base(WIDE_NET_SLOT_REQUESTS);
    const gaddr reply = openrac_guest_static(32);

    CHECK(rac3_mp_wide_bound(6) + 1 == wide_slots - 1);

    for (int i = 1; i >= 0; i--) {
        const gaddr client = request + (7 + i * 2) * 4;

        rac3_mp_wide_address(i, WIDE_RELEASE_ORDINAL);
        GREF(int, rac3_mp_wide_address(client, WIDE_RELEASE_STORE)) = 4;
    }

    for (int i = 0; i <= 1; i++) {
        const gaddr client = request + (7 + i * 2) * 4;

        CHECK(GREF(int, rac3_mp_wide_address(client, WIDE_RELEASE_TARGET)) == 4);
        CHECK(GREF(int, rac3_mp_wide_address(reply, WIDE_RELEASE_REPLY)) == i);
        GREF(int, rac3_mp_wide_address(client, WIDE_NET_SLOT_REQUESTS)) = -1;
    }
}

/* Talkers 0, 8 and 15 coexist without touching the next game option or mute. */
static void check_voice(void) {
    const gaddr settings = openrac_guest_static(0x1A4);
    const gaddr extra = openrac_guest_static(rac3_mp_wide_object_storage());
    const gaddr decoder = wide_base(WIDE_VOICE_DECODER);
    const gaddr mute = wide_base(WIDE_VOICE_MUTE);

    GREF(gaddr, GS_POINTER) = settings;
    rac3_mp_wide_object_clear(extra);
    rac3_mp_wide_object(extra);
    CHECK(rac3_mp_wide_span(0x1C) == 4 * (room_size - 1));
    CHECK(wide_object_offset(WIDE_GS_RESERVED) + 16 == 0x210);
    GREF(int, mute) = 1;
    const gaddr at = rac3_mp_wide_address(decoder + 32, WIDE_VOICE_DECODER);

    CHECK(GREF(int, at) == -1);
    GREF(int, at) = 5;
    GREF(uint8_t, settings + 0x19F) = 45;
    CHECK(rac3_mp_wide_address(1, WIDE_TALKING_READ) == 1);
    /* A room of 24 has a bit for the last client, and leaves slot 16's reservation alone. */
    const uint32_t last = 1u << (room_size - 1);
    const gaddr reserved = extra + wide_object_offset(WIDE_GS_RESERVED) + 16;

    GREF(uint8_t, settings + 0x19E) = rac3_mp_wide_address(last | 0x101, WIDE_TALKING_WRITE);
    CHECK(rac3_mp_wide_address(1, WIDE_TALKING_READ) == (last | 0x101));
    CHECK(GREF(uint8_t, reserved) == (room_size > 16 ? 0 : 0x81));
    CHECK(GREF(uint8_t, settings + 0x19F) == 45 && GREF(int, mute) == 1);
    const gaddr position = wide_base(WIDE_NET_SLOT_BY_CLIENT) + 8;

    GREF(uint8_t, rac3_mp_wide_address(position, WIDE_NET_SLOT_BY_CLIENT)) = 9;
    GREF(int, NET_CLIENT_COUNT) = 10;
    trace = 1;
    rac3_mp_wide_address(8, WIDE_TALKING_LEAVE);
    CHECK(strstr(last_log, "wide leave client=8 position=9 clients=9"));
    trace = 0;
    CHECK(rac3_mp_wide_address(1, WIDE_TALKING_READ) == (last | 1));
    CHECK(GREF(int, at) == -1 && GREF(int, mute) == 1);
    rac3_mp_wide_object(0);
    GREF(gaddr, GS_POINTER) = 0;
}

/* Checks all five channel 5 arrays before and after a short companion. */
static void check_end(void) {
    uint8_t scores[9 * 16], snapshot[sizeof scores];
    const uint32_t size = 9u * (uint32_t)(room_size - 8);

    overlay = 40;
    rac3_mp_wide_program_reset(overlay);

    for (uint32_t i = 0; i < size; i++) {
        scores[i] = (uint8_t)(i + 1);
    }

    rac3_mp_wide_end_unpack(scores, (int)size);
    memset(snapshot, 0, sizeof snapshot);
    rac3_mp_wide_end_unpack(snapshot, (int)size - 1);
    CHECK(rac3_mp_wide_end_pack(snapshot, sizeof snapshot) == (int)size);
    CHECK(!memcmp(scores, snapshot, size));

    const gaddr settings = openrac_guest_static(0x1A4);

    GREF(gaddr, GS_POINTER) = settings;
    const gaddr accounts = settings + 0x150;

    GREF(int, accounts + 4) = 7;
    GREF(int, rac3_mp_wide_settings(0x150, 8)) = 7;
    GREF(int, rac3_mp_wide_settings(0x150, 15)) = 8;
    CHECK(GREF(int, rac3_mp_wide_address(accounts + 32, WIDE_REMATCH)) == -1);
    CHECK(GREF(int, rac3_mp_wide_address(accounts + 60, WIDE_REMATCH)) == 8);
    GREF(int, RESULTS + RES_WINNER) = 15;
    CHECK(rac3_mp_wide_address(1, WIDE_WINNER_NAME) == rac3_mp_wide_results(0, 15));
    GREF(int, RESULTS + RES_WINNER) = room_size;
    CHECK(!GREF(uint8_t, rac3_mp_wide_address(1, WIDE_WINNER_NAME)));
}

/* func_L39_006C30A0 passes names and clans as pointers. At slot eight
 * their unadjusted addresses overlap the primary clan and skin arrays. */
static void check_staging_strings(void) {
    const gaddr settings = GREF(gaddr, GS_POINTER);
    const gaddr name = settings + 8 * 16;
    const gaddr clan = settings + 0x80 + 8 * 8;

    GREF(int32_t, name) = 71;
    GREF(int32_t, clan) = 72;
    GREF(int32_t, rac3_mp_wide_address(name, WIDE_GS_NAME)) = 73;
    GREF(int32_t, rac3_mp_wide_address(clan, WIDE_GS_CLAN)) = 74;
    CHECK(GREF(int32_t, name) == 71 && GREF(int32_t, clan) == 72);
    CHECK(GREF(int32_t, rac3_mp_wide_settings(0, 8)) == 73);
    CHECK(GREF(int32_t, rac3_mp_wide_settings(0x80, 8)) == 74);
}

/* Checks that the disc picker is unchanged and each extra colour needs a seat. */
static void test_team_choices(void) {
    CHECK(rac3_team_count(kRac3Deathmatch, 4) == WIDE_GAME);
    CHECK(rac3_team_count(kRac3Deathmatch, WIDE_GAME) == WIDE_GAME);
    CHECK(rac3_next_team(WIDE_GAME - 1, WIDE_GAME) == 0);

    /* Every wide capacity can select the ninth colour and wrap at its own limit. */
    for (int seats = WIDE_GAME + 1; seats <= WIDE_MAX; ++seats) {
        const int count = rac3_team_count(kRac3Deathmatch, seats);

        CHECK(count == (seats < 12 ? seats : 12));
        CHECK(rac3_team_count(0, seats) == 2 && rac3_team_count(1, seats) == 2);
        CHECK(rac3_next_team(WIDE_GAME - 1, count) == WIDE_GAME);
        CHECK(rac3_next_team(count - 1, count) == 0);
    }
}

/* Checks the team records and the winner for two players per colour across three pages. */
static void test_twelve_teams(void) {
    const gaddr record_label = openrac_guest_static(16);
    const int teams = WIDE_MAX / 2;
    const int last = teams - 1;
    const gaddr flag = GREF(gaddr, GS_POINTER) + SETTINGS_TEAM_PLAY;

    GREF(uint8_t, flag) = 1;

    /* Use the heroes set up by check_teams. The disc fills the first eight scores itself. */
    for (int i = 0; i < WIDE_MAX; ++i) {
        const int team = i % teams;

        const gaddr score =
            rac3_mp_wide_address(wide_base(WIDE_MODE_SCORE) + 4u * i, WIDE_MODE_SCORE);
        const gaddr suicide =
            rac3_mp_wide_address(wide_base(WIDE_MODE_SUICIDES) + 2u * i, WIDE_MODE_SUICIDES);

        GREF(int, rac3_mp_wide_player(i) + PLAYER_TEAM) = team;
        GREF(int16_t, rac3_mp_wide_settings(SETTINGS_TEAM, i)) = (int16_t)team;
        GREF(uint32_t, score) = (unsigned)team;
        GREF(int16_t, suicide) = 0;
        GREF(uint32_t, rac3_mp_wide_results(RES_SCORE, i)) = (unsigned)team;
        GREF(int16_t, rac3_mp_wide_results(RES_SUICIDES, i)) = 0;
    }

    rac3_mp_wide_end_results(1, NULL);
    CHECK(GREF(int, RESULTS + RES_WINNER) == last);
    CHECK(GREF(int, rac3_mp_wide_results(RES_TEAM, WIDE_MAX - 1)) == last);

    /* Members are kept in settings order on both sides of the disc boundary. */
    for (int team = 0; team < teams; ++team) {
        const gaddr record = RESULTS + RES_TEAMS + team * RES_TEAM_BYTES;

        CHECK(GREF(int, team_address(record + RES_TEAM_COUNT, WIDE_TEAM_STATS)) == 2);
        CHECK(GREF(int, team_address(record, WIDE_TEAM_IDS)) == team);
        CHECK(GREF(int, team_address(record + sizeof(int), WIDE_TEAM_IDS)) == team + teams);
    }

    /* A tie with the next colour goes to the team with fewer deaths. */
    GREF(int16_t, rac3_mp_wide_results(RES_SUICIDES, last)) = 2;
    CHECK(wide_winner(1) == -1);
    GREF(uint16_t, rac3_mp_wide_results(RES_SCORE, last) + 2) = 1;
    CHECK(wide_winner(1) == last - 1);

    /* A high team winner keeps its label. An individual winner uses the slot's name. */
    GREF(int, RESULTS + RES_IN_TEAMS) = 1;
    CHECK(rac3_mp_wide_address(record_label, WIDE_WINNER_NAME) == record_label);
    GREF(int, RESULTS + RES_IN_TEAMS) = 0;
    CHECK(rac3_mp_wide_address(record_label, WIDE_WINNER_NAME) == rac3_mp_wide_results(0, last));
    GREF(uint8_t, flag) = 0;
}

/* A ninth member aliases rating A in the game's layout, and FFA team
 * 15 lies beyond the native results. Verify both through the lobby sites. */
static void check_teams(void) {
    const gaddr heroes = wide_base(WIDE_MAP_PLAYERS);
    const gaddr record = RESULTS + RES_TEAMS;
    const gaddr last = record + 15 * RES_TEAM_BYTES;

    for (int i = 0; i < wide_slots; i++) {
        const gaddr player = openrac_guest_static(0x2550);

        GREF(gaddr, rac3_mp_wide_address(heroes + 4 * i, WIDE_MAP_PLAYERS)) = player;
        GREF(int16_t, rac3_mp_wide_settings(SETTINGS_CLIENT, i)) = i;
        GREF(float, rac3_mp_wide_settings(SETTINGS_VALUE_A, i)) = 10 + i;
        GREF(float, rac3_mp_wide_settings(SETTINGS_VALUE_B, i)) = 20 + i;
    }

    GREF(int, RESULTS + RES_GAME_TYPE) = kRac3Deathmatch;

    /* Only the full room has two complete rows of twelve. */
    if (wide_slots == WIDE_MAX) {
        test_twelve_teams();
    }

    /* Nine players on one side exercise the extended member list. */
    for (int i = 0; i < wide_slots; ++i) {
        GREF(int, rac3_mp_wide_player(i) + PLAYER_TEAM) = i < 9 ? 0 : i;
    }

    GREF(int, RESULTS + RES_TEAMS + 8 * RES_TEAM_BYTES) = 19;
    GREF(uint32_t, rac3_mp_wide_address(wide_base(WIDE_MODE_SCORE) + 60, WIDE_MODE_SCORE)) = 30000;
    GREF(int16_t, rac3_mp_wide_address(wide_base(WIDE_MODE_SUICIDES) + 30, WIDE_MODE_SUICIDES)) = 0;
    rac3_mp_wide_end_results(1, NULL);
    CHECK(GREF(int, RESULTS + RES_WINNER) == 15);
    CHECK(GREF(int, RESULTS + RES_TEAMS + 8 * RES_TEAM_BYTES) == 19);
    CHECK(GREF(int, rac3_mp_wide_address(record + 0x8C, WIDE_TEAM_STATS)) == 9);
    CHECK(GREF(int, rac3_mp_wide_address(record + 32, WIDE_TEAM_IDS)) == 8);
    CHECK(GREF(float, rac3_mp_wide_address(record + 32, WIDE_TEAM_A)) == 10);
    CHECK(GREF(float, rac3_mp_wide_address(record + 64, WIDE_TEAM_A)) == 18);
    CHECK(GREF(float, rac3_mp_wide_address(record + 96, WIDE_TEAM_B)) == 28);
    CHECK(GREF(int, rac3_mp_wide_address(last, WIDE_TEAM_IDS)) == 15);
    CHECK(GREF(int, rac3_mp_wide_address(last + 0x8C, WIDE_TEAM_STATS)) == 1);

    overlay = 39;
    rac3_mp_wide_program_reset(overlay);
    CHECK(GREF(int, rac3_mp_wide_address(last, WIDE_TEAM_IDS)) == 15);
}

/* Only two players finished. The high slot wins despite one suicide. */
static void check_winner(void) {
    const int last = wide_slots - 1;

    /* With nobody left there is no winner. */
    for (int i = 0; i < wide_slots; i++) {
        GREF(int16_t, rac3_mp_wide_settings(SETTINGS_CLIENT, i)) = -1;
    }

    CHECK(wide_winner(1) == -1);

    /* Put the two players at opposite ends of the results table. */
    for (int i = 0; i <= 1; i++) {
        const int slot = i ? last : 0;

        GREF(int16_t, rac3_mp_wide_settings(SETTINGS_CLIENT, slot)) = i;
        GREF(int16_t, rac3_mp_wide_settings(SETTINGS_TEAM, slot)) = i;
        GREF(int32_t, rac3_mp_wide_results(RES_TEAM, slot)) = slot;
        GREF(uint32_t, rac3_mp_wide_results(RES_SCORE, slot)) = 0;
        GREF(int16_t, rac3_mp_wide_results(RES_SUICIDES, slot)) = 2 - i;
    }

    CHECK(wide_winner(0) == last && wide_winner(1) == 1);
    GREF(int16_t, rac3_mp_wide_results(RES_SUICIDES, 0)) = 1;
    CHECK(wide_winner(0) == -1 && wide_winner(1) == -1);
    GREF(uint16_t, rac3_mp_wide_results(RES_SCORE, last) + 2u) = 1;
    CHECK(wide_winner(0) == 0 && wide_winner(1) == 0);
}

/* A delta can be coalesced and then replaced by a terminal event. */
static void check_damage(void) {
    const gaddr event = openrac_guest_static(0x5C);
    const gaddr stack = openrac_guest_static(WIDE_MAX);
    const gaddr share = wide_extension(WIDE_MODE_SHARE);

    GREF(int, stack + 8) = 123;
    GREF(uint8_t, stack) = 6;
    rac3_mp_wide_address(stack, WIDE_DAMAGE_CLEAR);
    CHECK(rac3_mp_wide_scratch(stack, 0) == stack);
    GREF(uint8_t, rac3_mp_wide_scratch(stack + 8, 8)) = 3;
    const gaddr send = rac3_mp_wide_address(stack, WIDE_DAMAGE_WRITE);

    CHECK(GREF(int, stack + 8) == 123 && GREF(uint8_t, send) == 6);
    GREF(int, event) = (4 + rac3_mp_wide_bound(8)) << 4;
    GREF(uint8_t, event + 0x54) = 4;
    memcpy(G(event + 16), G(send), (size_t)room_size);
    rac3_mp_wide_address(stack, WIDE_DAMAGE_CLEAR);
    rac3_mp_wide_address(event, WIDE_DAMAGE_MERGE);
    GREF(uint8_t, rac3_mp_wide_scratch(stack + 8, 8)) += 4;
    rac3_mp_wide_address(event, WIDE_DAMAGE_APPLY);
    CHECK(GREF(float, share) == 3.0f);

    GREF(int, event) = room_size << 4;
    GREF(uint8_t, event + 0x54) = 0;
    memcpy(G(event + 12), G(rac3_mp_wide_address(stack, WIDE_DAMAGE_WRITE)), (size_t)room_size);
    rac3_mp_wide_address(event, WIDE_DAMAGE_APPLY);
    CHECK(GREF(float, share) == 10.0f && GREF(float, share + 4) == 0.0f);
    GREF(int, event) = 8 << 4;
    CHECK(rac3_mp_wide_address(event, WIDE_DAMAGE_APPLY) == event);
    GREF(int, event) = 9 << 4;
    CHECK(rac3_mp_wide_address(event, WIDE_DAMAGE_APPLY) != event);
    CHECK(GREF(float, share) == 10.0f);
}

/* A synthetic type 7 UID and a whole hit whose damage and byte credit agree.
 * Channel 12 has two DME bytes then three words (seen in game code: guber_event_receive). */
#define DIRECTED_HEADER 14
#define TEST_CORE_UID 0xF7801001u
#define TEST_HIT 5

/* Writes the attacker's byte to a pending core event, as the game does before sending it.
 * A delta has a damage float ahead of the bytes (seen in game code: base_core_think). */
static void core_hit(gaddr event, gaddr stack, int slot, int owner, int delta) {
    /* Only a delta has a float before the credits. */
    const unsigned cursor = delta ? sizeof(float) : 0;
    const unsigned length = cursor + wide_slots;

    /* Clear the original frame and use the redirected byte for the actual slot. */
    memset(G(stack), 0, WIDE_GAME);
    rac3_mp_wide_address(stack, WIDE_DAMAGE_CLEAR);
    GREF(uint8_t, rac3_mp_wide_scratch(stack + slot, slot)) += TEST_HIT;

    /* Pack kind, length, sender and the 250 tick delay
     * (seen in game code: guber_events_send, moby_guber_event_send_block). */
    GREF(uint32_t, event) = delta | (length << 4) | ((owner & 7) << 10) | (250u << 13);
    GREF(int, event + 4) = 1;
    GREF(uint32_t, event + 8) = TEST_CORE_UID;
    GREF(uint8_t, event + 0x54) = (uint8_t)cursor;
    GREF(float, event + MP_CORE_HEADER) = TEST_HIT;
    memcpy(
        G(event + MP_CORE_HEADER + cursor),
        G(rac3_mp_wide_address(stack, WIDE_DAMAGE_WRITE)),
        wide_slots
    );
}

/* Checks local and relayed credit independently, including the sender bits shared by clients. */
static void check_core_delivery(gaddr event, int slot, int owner) {
    uint8_t packet[DIRECTED_HEADER + sizeof(float) + WIDE_MAX] =
        {2, CHANNEL_DELAYED_DIRECTED_MESSAGE};
    const size_t size = DIRECTED_HEADER + wide_slots + GREF(uint8_t, event + 0x54);
    const gaddr total = wide_extension(WIDE_MODE_SHARE) + sizeof(float) * (slot - WIDE_GAME);
    const gaddr remote = openrac_guest_static(EVENT_RECORD);

    /* The owner also delivers its pending record to itself. */
    GREF(int, NET_LOCAL_CLIENT) = owner;
    rac3_mp_wide_address(event, WIDE_EVENT_LOCAL);
    rac3_mp_wide_address(event, WIDE_EVENT_DISPATCH);
    CHECK(rac3_mp_wide_address(0, WIDE_EVENT_CLIENT) == (unsigned)owner);
    GREF(float, total) = 0;
    CHECK(rac3_mp_wide_address(event, WIDE_DAMAGE_APPLY) == event);
    CHECK(GREF(float, total) == TEST_HIT);

    /* The remote path passes inbox and delivery checks with either host role.
     * The two DME bytes precede the game event (seen in game code: dme_send_app). */
    memcpy(packet + 2, G(event), size - 2);
    CHECK(mp_validate_any(RELAY_ROOM_PACKET, 0, packet, size));
    CHECK(mp_validate_sender(RELAY_ROOM_PACKET, packet, size, owner, 0));
    CHECK(mp_validate_sender(RELAY_ROOM_PACKET, packet, size, owner, 1));
    CHECK(!mp_validate_sender(RELAY_ROOM_PACKET, packet, size, owner ^ 1, 0));
    /* The other console must have a different client to enter guber_event_receive. */
    GREF(int, NET_LOCAL_CLIENT) = owner ^ 1;
    memcpy(G(remote), packet + 2, size - 2);
    rac3_mp_wide_address(owner, WIDE_EVENT_SENDER);
    rac3_mp_wide_address(remote, WIDE_EVENT_RECEIVE);
    rac3_mp_wide_address(remote, WIDE_EVENT_DISPATCH);
    CHECK(rac3_mp_wide_address(0, WIDE_EVENT_CLIENT) == (unsigned)owner);

    /* The game's reader has consumed only the optional float at this point. */
    GREF(uint8_t, remote + 0x54) = GREF(uint8_t, event + 0x54);
    GREF(float, total) = 0;
    CHECK(rac3_mp_wide_address(remote, WIDE_DAMAGE_APPLY) == remote);
    CHECK(GREF(float, total) == TEST_HIT);
}

/* Checks the two compatible packets against the original fixed-size and delta rules. */
static void check_core_wire(gaddr event, gaddr moby) {
    uint8_t packet[2 * (DIRECTED_HEADER + WIDE_MAX) + sizeof(float)] =
        {2, CHANNEL_DELAYED_DIRECTED_MESSAGE};
    const gaddr players = wide_base(WIDE_MAP_PLAYERS);
    const unsigned size = DIRECTED_HEADER + WIDE_MAX;
    uint8_t* extra = packet + size;

    /* The pending hit has a high attacker. Add a low attacker to check for double credit. */
    memcpy(packet + 2, G(event), size - 2);
    packet[DIRECTED_HEADER] = 3;
    CHECK(!mp_validate_body(RELAY_ROOM_PACKET, 0, packet, size, WIDE_MAX - 1));
    CHECK(!mp_validate_body(RELAY_ROOM_PACKET, 0, packet, size, WIDE_MAX - sizeof(float)));

    /* Other guber types and other type 7 scripts do not acquire a new wire format. */
    packet[DIRECTED_HEADER - 1] ^= 1;
    CHECK(!mp_validate_any(RELAY_ROOM_PACKET, 0, packet, size));
    packet[DIRECTED_HEADER - 1] ^= 1;
    GREF(uint16_t, moby + 0xAA) = 0x0CBE;
    CHECK(!mp_core_packets(players, packet, size, WIDE_MAX));
    GREF(uint16_t, moby + 0xAA) = 0x1C57;
    CHECK(mp_core_packets(players, packet, size, WIDE_MAX) == 2);

    /* The short terminal event must still name the same core and client. */
    CHECK(mp_validate_sender(RELAY_ROOM_PACKET, packet, DIRECTED_HEADER + WIDE_GAME, 23, 0));
    CHECK((relay_le(packet + 2) & 0x3FF) == (WIDE_GAME << 4));
    CHECK((relay_le(packet + 2) >> 10) == (GREF(uint32_t, event) >> 10));
    CHECK(relay_le(packet + DIRECTED_HEADER - 4) == TEST_CORE_UID);
    CHECK(packet[DIRECTED_HEADER] == 3);

    /* The second event adds only the tail. Both events pass without a wide kind 0. */
    CHECK(mp_validate_sender(RELAY_ROOM_PACKET, extra, size + sizeof(float), 23, 0));
    CHECK((extra[2] & 15) == 1 && relay_le(extra + DIRECTED_HEADER) == 0);
    CHECK((relay_le(extra + 2) >> 10) == (GREF(uint32_t, event) >> 10));
    CHECK(!memcmp(extra + 6, packet + 6, DIRECTED_HEADER - 6));
    CHECK(!memcmp(extra + DIRECTED_HEADER + sizeof(float), G(event + MP_CORE_HEADER), WIDE_MAX));

    /* The first packet leaves the high score alone. The delta credits it exactly once. */
    const gaddr received = openrac_guest_static(EVENT_RECORD);
    const gaddr total = wide_extension(WIDE_MODE_SHARE) + sizeof(float) * (WIDE_EXTRA - 1);
    GREF(float, total) = 0;
    memcpy(G(received), packet + 2, MP_CORE_HEADER + WIDE_GAME);
    GREF(uint8_t, received + 0x54) = 0;
    CHECK(rac3_mp_wide_address(received, WIDE_DAMAGE_APPLY) == received);
    CHECK(GREF(float, total) == 0);
    memcpy(G(received), extra + 2, MP_CORE_HEADER + sizeof(float) + WIDE_MAX);
    GREF(uint8_t, received + 0x54) = sizeof(float);
    CHECK(rac3_mp_wide_address(received, WIDE_DAMAGE_APPLY) == received);
    CHECK(GREF(float, total) == TEST_HIT);

    /* No tail means no second event. */
    memcpy(packet + 2, G(event), size - 2);
    memset(packet + DIRECTED_HEADER + WIDE_GAME, 0, WIDE_EXTRA);
    CHECK(mp_core_packets(players, packet, size, WIDE_MAX) == 1);

    /* A legacy script size already passes unchanged, even with a high credit. */
    const unsigned fixed = 16;
    packet[2] = (uint8_t)(fixed << 4);
    packet[3] |= fixed >> 4;
    packet[DIRECTED_HEADER + fixed - 1] = TEST_HIT;
    CHECK(!mp_core_packets(players, packet, DIRECTED_HEADER + fixed, fixed));
    CHECK(mp_validate_body(RELAY_ROOM_PACKET, 0, packet, DIRECTED_HEADER + fixed, fixed));
}

/* Checks two pending events written in one frame, then another hit on the first object. */
static void check_pending_cores(gaddr event, gaddr stack) {
    const gaddr other = openrac_guest_static(EVENT_RECORD);
    const int first = 8, second = 15;
    const unsigned counts = MP_CORE_HEADER + sizeof(float);

    core_hit(event, stack, first, 0, 1);
    core_hit(other, stack, second, 0, 1);
    GREF(uint32_t, other + 8) = TEST_CORE_UID + 1;

    /* The pending read restores the first object's high credits after the second clear. */
    rac3_mp_wide_address(stack, WIDE_DAMAGE_CLEAR);
    rac3_mp_wide_address(event, WIDE_DAMAGE_MERGE);
    GREF(uint8_t, rac3_mp_wide_scratch(stack + first, first)) += 1;
    memcpy(G(event + counts), G(rac3_mp_wide_address(stack, WIDE_DAMAGE_WRITE)), WIDE_MAX);
    CHECK(GREF(uint8_t, event + counts + first) == TEST_HIT + 1);
    CHECK(GREF(uint8_t, event + counts + second) == 0);
    CHECK(GREF(uint8_t, other + counts + first) == 0);
    CHECK(GREF(uint8_t, other + counts + second) == TEST_HIT);
}

/* Checks host and guest core controllers separately from the player who fired. */
static void check_core(void) {
    const gaddr stack = openrac_guest_static(WIDE_GAME);
    const gaddr event = openrac_guest_static(EVENT_RECORD);
    const gaddr extra = openrac_guest_static(rac3_mp_wide_object_storage());
    const int slots[] = {8, 15, 23};
    uint8_t shot[2 + 36] = {2, CHANNEL_WEAPON_FIRE};

    room.capacity = WIDE_MAX;
    rac3_mp_wide_set_slots(room.capacity);
    GREF(gaddr, GS_POINTER) = openrac_guest_static(0x1A4);
    rac3_mp_wide_object_clear(extra);
    rac3_mp_wide_object(extra);

    /* Set up one type 7 object and the HP and timestamp fields read by base_core_net_event. */
    const gaddr object = openrac_guest_static(0x20);
    const gaddr moby = openrac_guest_static(MP_MOBY_BYTES);
    const gaddr vars = openrac_guest_static(0x90);
    GREF(uint32_t, object) = TEST_CORE_UID;
    GREF(gaddr, object + 0x18) = moby;
    GREF(uint16_t, moby + 0xAA) = 0x1C57;
    GREF(gaddr, moby + 0x68) = vars;
    GREF(float, vars + 0x30) = 100.0f;

    /* Check every map's list address, including the split-screen programs starting at 50. */
    for (overlay = 40; overlay <= PROGRAM_LAST; overlay++) {
        const int split = overlay >= 50;
        const struct mp_map_tables* map = mp_map_tables_of(overlay);
        rac3_mp_wide_program_reset(overlay);
        CHECK(map && map->lists == wide_base(WIDE_MAP_PLAYERS) + WIDE_GAME * sizeof(gaddr));
        GREF(gaddr, map->lists + 7 * sizeof(gaddr)) = object;
        CHECK(mp_core_vars(wide_base(WIDE_MAP_PLAYERS), TEST_CORE_UID) == vars);

        /* Maps 46 through 49 have the lists but no base_core_think in either catalogue. */
        if (overlay >= 46 && overlay <= 49) {
            continue;
        }

        /* Include both sides of the four-bit shot slot boundary. */
        for (unsigned i = 0; i < sizeof slots / sizeof slots[0]; i++) {
            const int slot = slots[i];
            const int client = slot - split;
            GREF(int16_t, rac3_mp_wide_settings(SETTINGS_CLIENT, client)) = (int16_t)client;
            GREF(int16_t, rac3_mp_wide_settings(SETTINGS_CLIENT, slot)) = (int16_t)client;
            shot[4] = (uint8_t)slot;
            CHECK(mp_validate_sender(RELAY_ROOM_PACKET, shot, sizeof shot, client, 0));
            CHECK(mp_validate_sender(RELAY_ROOM_PACKET, shot, sizeof shot, client, 1));

            /* The wire carries a gameplay slot even for the client's second player. */
            rac3_mp_wide_address(shot[4], WIDE_SHOT_SEEN);
            CHECK(rac3_mp_wide_address(slot & 15, WIDE_SHOT_SLOT) == (unsigned)slot);

            /* The controller can be the shooter or a different console. */
            const int owners[] = {0, client};

            /* Send both kinds of event from each controller. */
            for (unsigned role = 0; role < sizeof owners / sizeof owners[0]; role++) {
                const int owner = owners[role];

                /* A delta removes five HP and a terminal event removes the rest. */
                for (int delta = 1; delta >= 0; delta--) {
                    core_hit(event, stack, slot, owner, delta);
                    trace = 1;
                    check_core_delivery(event, slot, owner);
                    trace = 0;
                    char expected[64];
                    snprintf(expected, sizeof expected, "slot=%d credit=%d ", slot, TEST_HIT);
                    CHECK(strstr(last_log, expected));

                    /* The log reports the damage after the timestamp and HP checks. */
                    CHECK(strstr(last_log, delta ? "damage=5.00 hp=95.00" : "hp=0.00 kind=0"));
                }
            }
        }

        /* A guest controller with high and low credits needs both compatibility packets. */
        core_hit(event, stack, 23, 23, 0);
        check_core_wire(event, moby);
        check_pending_cores(event, stack);
    }
}

/* Exercise the sorted HUD rows without letting a header take widget 17. */
static void check_hud(void) {
    const gaddr frame = openrac_guest_static(0x1A0);
    const gaddr groups = rac3_mp_wide_address(frame, WIDE_HUD_GROUPS);
    const gaddr members = rac3_mp_wide_address(frame + 0xC0, WIDE_HUD_MEMBERS);

    CHECK(groups != frame && members >= groups + 16 * HUD_GROUP_BYTES);
    CHECK(rac3_mp_wide_address(frame + 15 * 24 + 20, WIDE_HUD_ROW) == groups + 15 * 24 + 20);

    for (int i = 0; i < 16; i++) {
        GREF(gaddr, groups + i * HUD_GROUP_BYTES + 20) = members + i * HUD_MEMBER_BYTES;
    }

    rac3_mp_wide_address(8, WIDE_HUD_COUNT);
    CHECK(rac3_mp_wide_address(1, WIDE_HUD_HEADERS) == 1);
    rac3_mp_wide_address(16, WIDE_HUD_COUNT);
    CHECK(rac3_mp_wide_address(1, WIDE_HUD_HEADERS) == 0);

    rac3_mp_wide_address(0x3000B, WIDE_RADAR_LABEL);
    CHECK(rac3_mp_wide_address(9, WIDE_RADAR_NEXT) == 9);
    rac3_mp_wide_address(0x3000C, WIDE_RADAR_LABEL);
    CHECK(rac3_mp_wide_address(10, WIDE_RADAR_NEXT) == (uint32_t)room_size);

    CHECK(rac3_mp_wide_address(15 * 4, WIDE_TEAM_LABEL) < 32);
}

/* Keeps the game's colors and gives every extra name a bright, distinct matching marker. */
static void test_team_colors(void) {
    /* Three bytes per name, two markers on disc and minimum luma and RGB spacing for extras. */
    enum {
        CHANNELS = 3,
        ORIGINAL_MARKERS = 2,
        MIN_LUMA = 170,
        MIN_DISTANCE = 50
    };

    const int before = wide_slots;
    const gaddr original = openrac_guest_static(WIDE_GAME * CHANNELS);

    /* A different value in each byte exposes a shifted copy of the game's palette. */
    for (int i = 0; i < WIDE_GAME * CHANNELS; ++i) {
        GREF(uint8_t, original + i) = (uint8_t)(i + 1);
    }

    wide_slots = WIDE_GAME;
    CHECK(rac3_mp_wide_address(original, WIDE_TEAM_RGB) == original);
    CHECK(rac3_mp_wide_address(original, WIDE_TEAM_MARKER) == original);

    /* A map can form the green or blue address before it asks for red. */
    wide_slots = WIDE_MAX;
    const gaddr rgb = rac3_mp_wide_address(original + 1, WIDE_TEAM_RGB) - 1;
    const gaddr markers = rac3_mp_wide_address(original, WIDE_TEAM_MARKER);

    CHECK(rac3_mp_wide_address(original, WIDE_TEAM_RGB) == rgb);
    CHECK(rac3_mp_wide_address(original + 2, WIDE_TEAM_RGB) == rgb + 2);
    CHECK(memcmp(G(rgb), G(original), WIDE_GAME * CHANNELS) == 0);
    CHECK(memcmp(G(markers), G(original), ORIGINAL_MARKERS * sizeof(uint32_t)) == 0);

    /* Rec. 601 luma in thousandths, and the same RGB in the marker's low three bytes. */
    for (int i = WIDE_GAME; i < WIDE_MAX; ++i) {
        const uint8_t* c = G(rgb + CHANNELS * i);
        const uint32_t packed = 0x80000000u | c[0] | c[1] << 8 | c[2] << 16;

        CHECK(299 * c[0] + 587 * c[1] + 114 * c[2] >= 1000 * MIN_LUMA);
        CHECK(GREF(uint32_t, markers + sizeof(uint32_t) * i) == packed);

        /* A small change to one channel would still look like the same color. */
        for (int j = 0; j < i; ++j) {
            /* The test filled the first eight triples with a byte counter. */
            const uint8_t* other = j < WIDE_GAME ? kTeamColors[j] : G(rgb + CHANNELS * j);
            const int r = c[0] - other[0];
            const int g = c[1] - other[1];
            const int b = c[2] - other[2];

            CHECK(r * r + g * g + b * b >= MIN_DISTANCE * MIN_DISTANCE);
        }
    }

    wide_slots = before;
}

/* The id of a unit made by the console that is client `client`, through func_00197498's site. */
static uint32_t unit_id(int client, uint32_t number) {
    GREF(int, NET_LOCAL_CLIENT) = client;
    return rac3_mp_wide_address((uint32_t)client << 28 | 2u << 24 | number, WIDE_UID_NEXT);
}

/* No two of a room's clients share an id, and each site reads its own client back. */
static void check_ids(void) {
    for (int size = WIDE_GAME; size <= WIDE_MAX; size++) {
        rac3_mp_wide_set_slots(size);

        for (int a = 0; a < size; a++) {
            const uint32_t id = unit_id(a, 7);

            CHECK(size > 16 || id == ((uint32_t)a << 28 | 0x02000007u));
            CHECK((id >> 24 & 15) == 2 && (id & 0x7FFFFF) == 7);
            CHECK(rac3_mp_wide_uid_creator(id) == (uint32_t)a);
            CHECK(rac3_mp_wide_address(id, WIDE_UID_SEEN) == id);
            CHECK(rac3_mp_wide_address(id >> 28, WIDE_UID_CREATOR) == (uint32_t)a);

            for (int b = 0; b < a; b++) {
                CHECK(unit_id(b, 7) != id);
            }

            /* A guber's place used 2048 times: its count's top bit is not the player's. */
            for (uint32_t used = 0x7FF; used < 0x801 && size > 16; used++) {
                CHECK(rac3_mp_wide_address(a, WIDE_UID_MAKER) == (uint32_t)a);
                const uint32_t guber = rac3_mp_wide_address(
                    (uint32_t)a << 28 | 7u << 24 | used << 12 | 5u, WIDE_UID_MADE
                );
                CHECK(rac3_mp_wide_uid_creator(guber) == (uint32_t)a && (guber & 0xFFF) == 5);
            }

            /* A shot's byte with its flags, and a push's shared with a rocket's number. */
            const uint32_t shot = (uint32_t)a | 0xC0;

            CHECK(rac3_mp_wide_address(shot, WIDE_SHOT_SEEN) == shot);
            CHECK(rac3_mp_wide_address(shot & 15, WIDE_SHOT_SLOT) == (uint32_t)a);

            const gaddr push = openrac_guest_static(16);

            GREF(uint8_t, push + 13) = (uint8_t)(rac3_mp_wide_address(a, WIDE_PUSH_SLOT) | 9u << 4);
            CHECK(GREF(uint8_t, push + 13) >> 4 == 9);
            GREF(uint8_t, push + 15) = size > 16 ? (uint8_t)rac3_mp_wide_push_slot() : 0xA5;
            CHECK(rac3_mp_wide_address(push + 13, WIDE_PUSH_SEEN) == push + 13);
            CHECK(
                rac3_mp_wide_address(GREF(uint8_t, push + 13) & 15, WIDE_PUSH_TARGET) == (uint32_t)a
            );
        }

        if (size > 16) {
            /* Nobody's id (creator -1) is no client's, as in a smaller room. */
            rac3_mp_wide_address(UINT32_MAX, WIDE_UID_MAKER);
            CHECK(rac3_mp_wide_uid_creator(rac3_mp_wide_address(0xF7000000u, WIDE_UID_MADE)) == 31);
        }
    }
}

/* The weapon buffers by the holder's slot: the port's own in a room past 8, each entry apart from the
 * others, and an address the game forms before the array's start as far before the port's. */
static void check_weapon_buffers(void) {
    static const int table[] = {
        WIDE_PLAYER_MOBYS,
        WIDE_LAVA_TRAIL,
        WIDE_LAVA_POINTS,
        WIDE_LAVA_SPLATS,
        WIDE_MORPH_BEAMS,
        WIDE_MORPH_STRAND_A,
        WIDE_MORPH_STRAND_B,
        WIDE_MORPH_RINGS,
    };

    for (size_t i = 0; i < sizeof table / sizeof *table; i++) {
        const uint32_t base = wide_table[table[i]].base, stride = wide_table[table[i]].stride;

        overlay = 40;
        rac3_mp_wide_set_slots(8);
        CHECK(rac3_mp_wide_address(base, table[i]) == base);
        rac3_mp_wide_set_slots(24);

        const gaddr moved = rac3_mp_wide_address(base, table[i]);

        CHECK(moved == wide_ext[table[i]]);
        CHECK(rac3_mp_wide_address(base - 16, table[i]) == moved - 16);
        CHECK(rac3_mp_wide_address(base + 0x40, table[i]) == moved + 0x40);
        memset(G(moved), 0x55, WIDE_MAX * stride);

        for (size_t j = 0; j < i; j++) {
            CHECK(GREF(uint8_t, wide_ext[table[j]]) == 0x55);
        }

        for (size_t j = i + 1; j < sizeof table / sizeof *table; j++) {
            CHECK(wide_ext[table[j]] == 0 || GREF(uint8_t, wide_ext[table[j]]) == 0);
        }
    }

    rac3_mp_wide_program_reset(40);

    for (size_t i = 0; i < sizeof table / sizeof *table; i++) {
        CHECK(GREF(uint8_t, wide_ext[table[i]]) == 0);
    }

    /* The protected values' banks are chosen as a map loads, for all of its play. */
    CHECK(rac3_mp_wide_banks != 0);
    rac3_mp_wide_set_slots(8);
    CHECK(rac3_mp_wide_banks != 0);
    rac3_mp_wide_program_reset(40);
    CHECK(rac3_mp_wide_banks == 0);
}

/* Land from x 0 to 6.5 at height 10, the sea's floor below it elsewhere. */
static int spawn_line(int from, int to, int flags, int moby, int x) {
    const float* a = (const float*)G((gaddr)from);
    const float* b = (const float*)G((gaddr)to);
    const float ground = a[0] > -0.1f && a[0] < 6.5f ? 10.0f : -5.0f;

    CHECK(flags == SPAWN_FLAGS && moby == 0x9000 && !x);

    if (a[2] < ground || b[2] > ground) {
        return 0;
    }

    GREF(float, SPAWN_HIT + 8u) = ground;

    return 1;
}

/* The game's own line: 0.9 to the next slot, along x. */
static void spawn_game(gaddr hero, gaddr position, gaddr rotation, int initial) {
    CHECK(initial);
    GREF(float, position) = 0.9f * (float)GREF(int32_t, hero + PLAYER_SLOT);
    GREF(float, position + 4) = 20.0f;
    GREF(float, position + 8) = 10.0f;
    GREF(float, rotation + 8) = 1.5707964f;
}

/* Every player of a full room starts on land, and in a place of its own. */
static void check_spawns(void) {
    const gaddr hero = openrac_guest_static(0x2600), at = openrac_guest_static(32);
    const gaddr settings = openrac_guest_static(0x200), points = openrac_guest_static(0x100);
    const gaddr before = GREF(gaddr, GS_POINTER);

    float place[WIDE_MAX][2];

    openrac_guest_sp = openrac_guest_static(256) + 256;
    GREF(gaddr, GS_POINTER) = settings;
    GREF(int32_t, settings + GS_PLAYERS) = 24;
    GREF(gaddr, rac3_mp_wide_mode() + MODE_POINTS) = points;
    GREF(gaddr, hero + PLAYER_MOBY) = 0x9000;

    for (int mode = 1; mode <= MODE_DEATHMATCH; mode++) {
        GREF(int32_t, settings + GS_MODE) = mode;

        for (int i = 0; i < DEATHMATCH_POINTS; i++) {
            GREF(int32_t, points + 4u * (uint32_t)i) = i < 7 ? i : -1;
        }

        rac3_mp_wide_set_slots(24);

        for (int i = 0; i < (mode == 1 ? WIDE_MAX : 21); i++) {
            GREF(int32_t, hero + PLAYER_SLOT) = i;
            rac3_mp_wide_spawn(hero, at, at + 16, 1, spawn_game, spawn_line);
            CHECK(GREF(int32_t, hero + PLAYER_SLOT) == i);
            place[i][0] = GREF(float, at);
            place[i][1] = GREF(float, at + 4);
            CHECK(place[i][0] < 6.5f && GREF(float, at + 8) == 10.0f);

            for (int j = 0; j < i; j++) {
                CHECK(hypotf(place[i][0] - place[j][0], place[i][1] - place[j][1]) > 0.8f);
            }
        }
    }

    /* A point for each player: the game's own choice. */
    for (int i = 0; i < DEATHMATCH_POINTS; i++) {
        GREF(int32_t, points + 4u * (uint32_t)i) = i;
    }

    GREF(int32_t, hero + PLAYER_SLOT) = 20;
    rac3_mp_wide_spawn(hero, at, at + 16, 1, spawn_game, spawn_line);
    CHECK(GREF(float, at) == 18.0f && GREF(float, at + 4) == 20.0f);

    /* Two players left with 32 points each: slot 5 shares slot 1's. */
    GREF(int32_t, settings + GS_PLAYERS) = 2;
    GREF(int32_t, hero + PLAYER_SLOT) = 5;
    rac3_mp_wide_spawn(hero, at, at + 16, 1, spawn_game, spawn_line);
    CHECK(fabsf(GREF(float, at) - 0.9f) < 0.01f && GREF(float, at + 4) != 20.0f);

    rac3_mp_wide_set_slots(8);
    GREF(gaddr, GS_POINTER) = before;
}

/* Exercises both slot encodings. The argument sets the initial room size, 16 by default. */
int main(int argc, char** argv) {
    room_size = argc > 1 ? atoi(argv[1]) : room_size;
    CHECK(rac3_mp_wide_object_size() == 0x2E0 && rac3_mp_wide_object_storage() == 0x2E8);
    rac3_mp_wide_set_slots(24);
    CHECK(rac3_mp_wide_slots() == 24 && rac3_mp_wide_limit() == 24);
    CHECK(rac3_mp_wide_object_size() == 0x2E8);
    rac3_mp_wide_set_slots(4);
    CHECK(rac3_mp_wide_slots() == 8);
    CHECK(rac3_mp_wide_address(16, WIDE_PENDING_INDEX) == 15);

    for (int i = WIDE_GAME; i <= WIDE_MAX; i++) {
        wide_slots = i;
        check_leave(i);
    }

    check_resets();
    check_rows();
    check_owners();
    check_election_log();
    check_events();
    check_sync();
    check_push();
    check_departures();
    check_release();
    check_voice();
    check_end();
    check_staging_strings();
    test_team_choices();
    check_teams();
    check_winner();
    check_damage();
    check_hud();
    test_team_colors();
    check_programs();
    check_shadow_directions();
    check_weapon_buffers();
    check_ids();
    check_offline();
    check_spawns();
    check_core();

    return 0;
}
