/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_state.h. A copy, packed whole (coop_pack.h), is a head, the port's map of its own
 * memory (openrac_guest_snapshot_metadata_save), the text literals and the translated statics it
 * names, and then each page: its number, 2 bytes, and its 4096.
 *
 * After the statics come the parts of the port's own memory that asked for it (coop_state_add).
 *
 * What the port's own C keeps in game memory (openrac_guest_static) is not handed over: its
 * place depends on what each computer did before, and the C holds its address. */
#include "openrac/coop_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/coop_pack.h"
#include "openrac/guest.h"

#define COPY_MAGIC 0x31504F43u /* "COP1" */
/* The most a copy unpacks to: every page, the port's texts and statics, and the map. */
#define COPY_MOST (48u << 20)
#define STATICS_END (GUEST_STATICS + GUEST_STATICS_SIZE)

struct copy_head {
    uint32_t magic, size; /* of everything, unpacked */
    openrac_guest_allocation_state places;
    uint32_t map, texts, statics, parts, pages;
};

/* What is each computer's own while they are in step, from and to before. */
#define OWN_MOST 16

static struct {
    gaddr from, end;
} s_own[OWN_MOST];

static size_t s_own_count;

#define PARTS_MOST 32

static struct {
    uint8_t* bytes;
    uint32_t size;
} s_parts[PARTS_MOST];

static int s_part_count;
static uint32_t s_parts_size;

void coop_state_add(void* bytes, uint32_t size) {
    if (s_part_count == PARTS_MOST) {
        fprintf(stderr, "[error] co-op: too many parts of memory to hand over\n");
        abort();
    }

    s_parts[s_part_count].bytes = bytes;
    s_parts[s_part_count++].size = size;
    s_parts_size += size;
}

void coop_state_leave_out(gaddr from, gaddr end) {
    if (s_own_count == OWN_MOST) {
        fprintf(stderr, "[error] co-op: too many parts of memory to leave out\n");
        abort();
    }

    s_own[s_own_count].from = from;
    s_own[s_own_count++].end = end;
}

static gaddr page_at(unsigned page) {
    return page < GUEST_RAM_SIZE / COOP_PAGE
               ? page * COOP_PAGE
               : GUEST_SCRATCHPAD + (page * COOP_PAGE - GUEST_RAM_SIZE);
}

/* The sum of `count` words from `p`, going on from `sum`. */
static uint32_t add_words(uint64_t sum, const uint8_t* p, size_t count) {
    for (size_t i = 0; i < count; i++) {
        uint32_t word;

        memcpy(&word, p + i * 4, 4);
        sum = (sum ^ word) * 0x100000001B3ull;
        sum ^= sum >> 29;
    }

    return (uint32_t)(sum ^ sum >> 32);
}

void coop_state_sums(uint32_t sums[COOP_PAGES]) {
    for (unsigned i = 0; i < COOP_PAGES; i++) {
        sums[i] = add_words(1, G(page_at(i)), COOP_PAGE / 4);
    }
}

uint32_t coop_state_check(unsigned first, unsigned end) {
    uint32_t sum = 1;

    for (unsigned i = first; i < end && i < COOP_PAGES; i++) {
        const gaddr page = page_at(i);
        gaddr at = page;

        for (size_t k = 0; k < s_own_count; k++) {
            if (s_own[k].end <= at || s_own[k].from >= page + COOP_PAGE) {
                continue;
            }

            if (s_own[k].from > at) {
                sum = add_words(sum, G(at), (s_own[k].from - at) / 4);
            }

            at = s_own[k].end < page + COOP_PAGE ? s_own[k].end : page + COOP_PAGE;
        }

        sum = add_words(sum, G(at), (page + COOP_PAGE - at) / 4);
    }

    /* The port's own parts with the first share. */
    for (int i = 0; first == 0 && i < s_part_count; i++) {
        for (uint32_t k = 0; k < s_parts[i].size; k++) {
            sum = (sum ^ s_parts[i].bytes[k]) * 16777619u;
        }
    }

    return sum;
}

uint8_t* coop_state_pack(const uint32_t theirs[COOP_PAGES], size_t* size) {
    static uint32_t ours[COOP_PAGES];
    struct copy_head head = {.magic = COPY_MAGIC};
    size_t map = 0;

    coop_state_sums(ours);

    for (unsigned i = 0; i < COOP_PAGES; i++) {
        if (ours[i] != theirs[i] && head.pages++ < 40) {
            fprintf(stderr, " %06x", (unsigned)page_at(i));
        }
    }

    fprintf(stderr, " : %u pages differ\n", head.pages);

    openrac_guest_get_allocation_state(&head.places);
    head.texts = head.places.strings_end - GUEST_STRINGS;
    head.statics = STATICS_END - head.places.static_sites_begin;

    const size_t room = sizeof head + openrac_guest_snapshot_metadata_size() + head.texts
                        + head.statics + s_parts_size + head.pages * (COOP_PAGE + 2u);
    uint8_t* plain = malloc(room);
    uint8_t* packed = malloc(coop_pack_room(room));

    if (plain == NULL || packed == NULL
        || openrac_guest_snapshot_metadata_save(plain + sizeof head, room - sizeof head, &map)
               != 0) {
        free(plain);
        free(packed);
        return NULL;
    }

    uint8_t* p = plain + sizeof head + map;

    memcpy(p, G(GUEST_STRINGS), head.texts);
    p += head.texts;
    memcpy(p, G(head.places.static_sites_begin), head.statics);
    p += head.statics;
    head.parts = s_parts_size;

    for (int i = 0; i < s_part_count; i++) {
        memcpy(p, s_parts[i].bytes, s_parts[i].size);
        p += s_parts[i].size;
    }

    for (unsigned i = 0; i < COOP_PAGES; i++) {
        if (ours[i] != theirs[i]) {
            *p++ = (uint8_t)i;
            *p++ = (uint8_t)(i >> 8);
            memcpy(p, G(page_at(i)), COOP_PAGE);
            p += COOP_PAGE;
        }
    }

    head.map = (uint32_t)map;
    head.size = (uint32_t)(p - plain);
    memcpy(plain, &head, sizeof head);

    /* The size first: what unpacks it needs the room. */
    memcpy(packed, &head.size, 4);
    *size = 4 + coop_pack(plain, head.size, packed + 4);
    free(plain);
    return packed;
}

/* Whether the unpacked copy's parts are all inside it and name real places. */
static int copy_fits(const struct copy_head* head, const uint8_t* plain) {
    const size_t before =
        sizeof *head + (size_t)head->map + head->texts + head->statics + head->parts;

    if (head->magic != COPY_MAGIC || head->pages > COOP_PAGES || head->map > head->size
        || head->texts > GUEST_STRINGS_SIZE || head->statics > GUEST_STATICS_SIZE
        || head->parts != s_parts_size || head->places.strings_end != GUEST_STRINGS + head->texts
        || head->places.static_sites_begin != STATICS_END - head->statics
        || head->size != before + (size_t)head->pages * (COOP_PAGE + 2u)) {
        return 0;
    }

    for (uint32_t i = 0; i < head->pages; i++) {
        const uint8_t* p = plain + before + (size_t)i * (COOP_PAGE + 2u);

        if ((p[0] | (unsigned)p[1] << 8) >= COOP_PAGES) {
            return 0;
        }
    }

    return 1;
}

/* What differed, in the log: the first words of each page. */
static void tell_words(gaddr page, const uint8_t* theirs) {
    int told = 0;

    for (gaddr at = 0; at < COOP_PAGE && told < 4; at += 4) {
        uint32_t here, there;

        memcpy(&here, G(page + at), 4);
        memcpy(&there, theirs + at, 4);

        if (here != there) {
            fprintf(
                stderr,
                "%s%06x %08x/%08x",
                told++ == 0 ? "[info] co-op: apart " : ", ",
                (unsigned)(page + at),
                here,
                there
            );
        }
    }

    if (told != 0) {
        fputc('\n', stderr);
    }
}

/* Puts the parts of a copy that fits in their places. Returns 0, with nothing changed, for a
 * map that is not this build's. */
static int take_copy(const struct copy_head* head, const uint8_t* plain) {
    const uint8_t* map = plain + sizeof *head;
    const uint8_t* texts = map + head->map;
    const uint8_t* statics = texts + head->texts;
    openrac_guest_allocation_state before;

    openrac_guest_get_allocation_state(&before);

    /* The other's translated statics would lie over what the port's C holds here. */
    if (head->places.static_sites_begin < before.statics_end
        || openrac_guest_snapshot_metadata_load(map, head->map, &head->places) != 0) {
        return 0;
    }

    memcpy(G(GUEST_STRINGS), texts, head->texts);
    memcpy(G(head->places.static_sites_begin), statics, head->statics);

    /* The port's own statics here stay: the map's end moves past them again. */
    if (before.statics_end > head->places.statics_end) {
        (void)openrac_guest_static(before.statics_end - head->places.statics_end);
    }

    const uint8_t* part = statics + head->statics;

    for (int i = 0; i < s_part_count; i++) {
        memcpy(s_parts[i].bytes, part, s_parts[i].size);
        part += s_parts[i].size;
    }

    for (uint32_t i = 0; i < head->pages; i++) {
        const uint8_t* p = part + (size_t)i * (COOP_PAGE + 2u);

        tell_words(page_at(p[0] | (unsigned)p[1] << 8), p + 2);
        memcpy(G(page_at(p[0] | (unsigned)p[1] << 8)), p + 2, COOP_PAGE);
    }

    return 1;
}

int coop_state_apply(const uint8_t* copy, size_t size) {
    struct copy_head head;
    uint32_t room;

    if (size < 4) {
        return 0;
    }

    memcpy(&room, copy, 4);

    if (room < sizeof head || room > COPY_MOST) {
        return 0;
    }

    uint8_t* plain = malloc(room);
    int taken = 0;

    if (plain != NULL && coop_unpack(copy + 4, size - 4, plain, room)) {
        memcpy(&head, plain, sizeof head);
        taken = head.size == room && copy_fits(&head, plain) && take_copy(&head, plain);
    }

    free(plain);
    return taken;
}
