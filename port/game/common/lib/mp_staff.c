/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Who may do what on a game server, the acts themselves, reports with their proof, the lists only
 * its staff reads, and what was done to this player (openrac/mp_server.h). The packets are in Up Your
 * Arsenal's docs/MP_PROTOCOL.md, "Game administration"; its own copy is mp_admin.c. The server
 * decides about everything here: what this file refuses it would refuse too. */
#include <stdio.h>
#include <string.h>

#include "mp_text.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/mp_server.h"
#include "openrac/net_wire.h"
#include "openrac/social.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof(a)[0]))
#define PEOPLE 64
#define SHOWN_LINES 64
#define SANCTIONS 8
/* The operations of PACKET_ADMIN beside those of enum openrac_staff_list. */
#define ACT 0
#define REVIEW 4
#define CLOSE 5
#define BROADCAST 6
#define EDIT 7
#define LIFT 8
#define TEAM 9
#define DETAIL 10
#define VOICE_MUTE 11
#define PROOF_BYTES 40
#define PROOF_MS 120000 /* so long the server knows a line it delivered */
#define PROOFS_MOST 20
#define OLD_POWERS 511u /* before EXT_ADMIN */
#define ALL_POWERS 4095u
#define WEEK 10080 /* minutes, a moderator's longest */

typedef openrac_net_reader reader;
typedef struct openrac_server_frame frame;

struct member {
    int32_t session;
    unsigned powers;
    int role;
    char key[65];
};

/* A line of chat as the server sent it, with the server's receipt. */
struct proof {
    int32_t sender, message;
    int64_t received;
    uint8_t receipt[PROOF_BYTES], raw[320];
    int length;
};

struct page {
    int loaded, number, more, count;
    openrac_staff_row rows[OPENRAC_STAFF_PAGE];
};

static struct {
    struct member people[PEOPLE];
    int game_mutes;
    char issuer[65];
    struct page pages[3];
    openrac_report_detail detail;
    int asked; /* the report asked for last: a slower answer about another is dropped */
    int answer, team;
    openrac_staff_sanction sanctions[SANCTIONS];
    int64_t ends[SANCTIONS];
    int sanction_count, sanctioned;
    struct proof pending, shown[SHOWN_LINES];
    unsigned next;
} staff = {.team = -1};

/* ---- Writing ---- */

static void put_u8(frame* f, int v) {
    openrac_net_put_u8(f->bytes, &f->size, v);
}

static void put_i32(frame* f, int32_t v) {
    openrac_net_put_i32(f->bytes, &f->size, v);
}

static void put_text(frame* f, const char* text) {
    openrac_net_put_text(f->bytes, &f->size, text);
}

/* The staff's packets go over TLS only, to a server that knows them. */
static int available(void) {
    const openrac_server_link* link = openrac_server_link_now();

    return link != NULL && link->admin && link->secure;
}

static int send(int packet, const frame* f) {
    return available() && openrac_server_link_now()->send(packet, f->bytes, f->size);
}

/* ---- Texts ---- */

/* Whether every character of `text`, well formed UTF-8, is one that can be seen. */
static int prints(const uint8_t* s) {
    while (*s) {
        uint32_t c = *s++;

        if (c >= 0x80) {
            const int tails = c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;

            if (c < 0xC2 || c > 0xF4) {
                return 0;
            }

            c &= 0x7Fu >> (tails + 1);

            for (int i = 0; i < tails; i++) {
                if ((*s & 0xC0) != 0x80) {
                    return 0;
                }

                c = c << 6 | (*s++ & 0x3Fu);
            }

            /* Written longer than it is, half of a pair, or past the last character. */
            if ((tails == 2 && c < 0x800) || (tails == 3 && c < 0x10000)
                || (c >= 0xD800 && c <= 0xDFFF) || c > 0x10FFFF) {
                return 0;
            }
        }

        /* Control characters, and those that hide or turn the text around them. */
        if (c < 0x20 || (c >= 0x7F && c <= 0x9F) || (c >= 0x200B && c <= 0x200F)
            || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF) {
            return 0;
        }
    }

    return 1;
}

static int good_text(const char* text, size_t most, int optional) {
    return text != NULL && strlen(text) <= most && (optional || strspn(text, " ") < strlen(text))
           && prints((const uint8_t*)text);
}

/* A field of the server's: whole, with no more after a zero. */
static int read_text(reader* r, char* out, size_t size, int optional) {
    return openrac_net_read_field(r, out, size) && good_text(out, size - 1, optional);
}

/* ---- People ---- */

static const struct member* find(int32_t session) {
    for (int i = 0; i < PEOPLE && session > 0; i++) {
        if (staff.people[i].session == session) {
            return &staff.people[i];
        }
    }

    return NULL;
}

static int own_role(void) {
    const openrac_server_link* link = openrac_server_link_now();

    return link != NULL ? openrac_staff_role(link->session) : OPENRAC_STAFF_PLAYER;
}

int openrac_staff_role(int32_t session) {
    const struct member* m = find(session);

    return m != NULL && available() ? m->role : OPENRAC_STAFF_PLAYER;
}

unsigned openrac_staff_powers(int32_t session) {
    const openrac_server_link* link = openrac_server_link_now();
    const struct member* m = find(session);

    return m != NULL && link != NULL && link->secure && session != link->session ? m->powers : 0;
}

const char* openrac_staff_key(int32_t session) {
    const struct member* m = find(session);

    return m != NULL ? m->key : "";
}

int openrac_staff_blocked(int32_t session) {
    const char* key = openrac_staff_key(session);

    return key[0] != 0 && openrac_social_blocked(key);
}

int openrac_staff_manages(int role) {
    return role == OPENRAC_STAFF_ADMIN || role == OPENRAC_STAFF_OWNER;
}

int openrac_staff_reviews(int role) {
    return openrac_staff_manages(role) || role == OPENRAC_STAFF_MODERATOR;
}

int openrac_staff_game_mutes(void) {
    return staff.game_mutes && available();
}

int openrac_staff_limit(void) {
    return own_role() == OPENRAC_STAFF_MODERATOR ? WEEK : 0;
}

const char* openrac_staff_issuer(void) {
    return staff.issuer;
}

const char* openrac_staff_reason(int index) {
    static const char* const reasons[] =
        {"Cheating",
         "Harassment or hate",
         "Offensive name",
         "Spam",
         "Leaving or idling",
         "Something else"};

    return index >= 0 && index < COUNT(reasons) ? reasons[index] : NULL;
}

static void forget_pages(void) {
    staff.asked = 0;
    memset(staff.pages, 0, sizeof staff.pages);
    memset(&staff.detail, 0, sizeof staff.detail);
}

/* PARTY_ROLES: everybody around, their key and what this player may do to them. */
static int read_roles(reader r) {
    const int admin = openrac_server_link_now()->admin;
    const int before = own_role();
    struct member next[PEOPLE] = {0};
    char issuer[65] = "";
    int mutes = 0;
    const int count = r.n ? openrac_net_read_u8(&r) : PEOPLE + 1;

    if (count > (admin ? PEOPLE : PEOPLE / 2)) {
        return 0;
    }

    for (int i = 0; i < count; i++) {
        struct member* m = &next[i];

        if (r.n < 8) {
            return 0;
        }

        m->session = openrac_net_read_i32(&r);
        m->powers = (unsigned)openrac_net_read_u16(&r);

        for (int j = 0; j < i; j++) {
            if (next[j].session == m->session) {
                return 0;
            }
        }

        if (m->session < 1 || m->powers > (admin ? ALL_POWERS : OLD_POWERS)
            || !openrac_net_read_field(&r, m->key, sizeof m->key)
            || (m->key[0] && strspn(m->key, "0123456789abcdef") != 64)) {
            return 0;
        }

        if (admin && (!r.n || (m->role = openrac_net_read_u8(&r)) > OPENRAC_STAFF_MODERATOR)) {
            return 0;
        }
    }

    if (admin) {
        static const char LETTERS[] = "abcdefghijklmnopqrstuvwxyz0123456789_-";

        if (!openrac_net_read_field(&r, issuer, sizeof issuer)
            || strspn(issuer, LETTERS) != strlen(issuer) || r.n != 1 || r.p[0] > 1) {
            return 0;
        }

        mutes = openrac_net_read_u8(&r);
    }

    if (r.n) {
        return 0;
    }

    memcpy(staff.people, next, sizeof staff.people);
    memcpy(staff.issuer, issuer, sizeof staff.issuer);
    staff.game_mutes = mutes;

    /* An admin made a moderator must not keep the pages only an admin reads. */
    if (!openrac_staff_reviews(own_role())
        || (openrac_staff_manages(before) && !openrac_staff_manages(own_role()))) {
        forget_pages();
    }

    openrac_social_reset_peers();

    for (int i = 0; i < count; i++) {
        openrac_social_bind(next[i].session, next[i].key);
    }

    return 1;
}

/* ---- Acts ---- */

/* The lengths the server takes, in minutes; 0 is for ever. */
static int good_length(int minutes) {
    static const int LENGTHS[] = {0, 10, 60, 1440, WEEK, 43200};
    const int limit = openrac_staff_limit();

    for (int i = 0; i < COUNT(LENGTHS); i++) {
        if (LENGTHS[i] == minutes) {
            return !limit || (minutes && minutes <= limit);
        }
    }

    return 0;
}

/* Whether 0 minutes of this act means no length at all. */
static int without_length(int operation) {
    switch (operation) {
        case OPENRAC_STAFF_KICK:
        case OPENRAC_STAFF_TEAM:
        case OPENRAC_STAFF_GRANT:
        case OPENRAC_STAFF_REVOKE:
            return 1;
        case OPENRAC_STAFF_MUTE_CHAT:
        case OPENRAC_STAFF_MUTE_VOICE:
            return openrac_staff_game_mutes();
        default:
            return 0;
    }
}

int openrac_staff_act(int32_t session, int operation, int minutes, int team, const char* reason) {
    frame f = {.size = 0};

    if (operation < 0 || operation >= OPENRAC_STAFF_CLOSE || operation == OPENRAC_STAFF_REPORT
        || !(openrac_staff_powers(session) & 1u << operation)
        || !(good_length(minutes) || (!minutes && without_length(operation)))
        || !good_text(reason, 128, 0) || team < 0 || team > 1) {
        return 0;
    }

    put_u8(&f, ACT);
    put_u8(&f, operation);
    put_i32(&f, session);
    put_i32(&f, minutes);

    if (operation == OPENRAC_STAFF_TEAM) {
        put_u8(&f, team);
    }

    put_text(&f, reason);

    return send(PACKET_ADMIN, &f);
}

/* The last lines shown here, oldest first, each with the server's receipt. */
static void put_proofs(frame* f) {
    const struct proof* lines[PROOFS_MOST];
    const int64_t now = openrac_net_ms();
    int count = 0;

    for (unsigned i = 0; i < SHOWN_LINES && count < PROOFS_MOST; i++) {
        const struct proof* line = &staff.shown[(staff.next - i - 1) % SHOWN_LINES];

        if (line->length && now - line->received < PROOF_MS) {
            lines[count++] = line;
        }
    }

    put_u8(f, count);

    while (count > 0) {
        const struct proof* line = lines[--count];

        openrac_net_put_bytes(f->bytes, &f->size, line->receipt, 8);
        put_u8(f, line->length >> 8);
        put_u8(f, line->length);
        openrac_net_put_bytes(f->bytes, &f->size, line->raw, (size_t)line->length);
    }
}

int openrac_staff_report(int32_t session, int reason, const char* note, int share) {
    frame f = {.size = 0};

    if (!(openrac_staff_powers(session) & 1u << OPENRAC_STAFF_REPORT)
        || openrac_staff_reason(reason) == NULL || !good_text(note, 256, 1)
        || (share && !staff.issuer[0])) {
        return 0;
    }

    put_u8(&f, 0);
    put_i32(&f, session);
    put_u8(&f, reason);
    put_u8(&f, share != 0);

    if (share) {
        put_text(&f, staff.issuer);
    }

    put_text(&f, note);
    put_proofs(&f);
    /* No observations of the match itself: no generation, slot or samples. */
    put_i32(&f, 0);
    put_u8(&f, 0);
    put_u8(&f, 0);

    return send(PACKET_REPORT, &f);
}

/* ---- The staff's lists ---- */

/* A moderator reads the reports, and no other list. */
static int may_read(int list) {
    const int role = own_role();

    return list == OPENRAC_STAFF_REPORTS ? openrac_staff_reviews(role) : openrac_staff_manages(role);
}

int openrac_staff_ask(int list, int page) {
    frame f = {.size = 0};

    if (list < OPENRAC_STAFF_REPORTS || list > OPENRAC_STAFF_BANS || !may_read(list) || page < 0
        || page > 0xFFFF) {
        return 0;
    }

    put_u8(&f, list);
    put_u8(&f, page >> 8);
    put_u8(&f, page);

    return send(PACKET_ADMIN, &f);
}

int openrac_staff_count(int list, int* page, int* more) {
    if (list < OPENRAC_STAFF_REPORTS || list > OPENRAC_STAFF_BANS || !staff.pages[list - 1].loaded
        || !may_read(list)) {
        return -1;
    }

    const struct page* shown = &staff.pages[list - 1];

    if (page != NULL) {
        *page = shown->number;
    }
    if (more != NULL) {
        *more = shown->more;
    }

    return shown->count;
}

const openrac_staff_row* openrac_staff_item(int list, int index) {
    return index >= 0 && index < openrac_staff_count(list, NULL, NULL)
               ? &staff.pages[list - 1].rows[index]
               : NULL;
}

int openrac_staff_ask_detail(int id) {
    frame f = {.size = 0};

    if (!may_read(OPENRAC_STAFF_REPORTS) || id <= 0) {
        return 0;
    }

    staff.asked = id;
    staff.detail.id = 0;
    put_u8(&f, DETAIL);
    put_i32(&f, id);

    return send(PACKET_ADMIN, &f);
}

const openrac_report_detail* openrac_staff_detail(int id) {
    return id > 0 && staff.detail.id == id && may_read(OPENRAC_STAFF_REPORTS) ? &staff.detail
                                                                              : NULL;
}

int openrac_staff_review(int id, int accept) {
    frame f = {.size = 0};

    if (!openrac_staff_manages(own_role()) || id <= 0) {
        return 0;
    }

    put_u8(&f, REVIEW);
    put_i32(&f, id);
    put_u8(&f, accept != 0);

    return send(PACKET_ADMIN, &f);
}

static int change(int operation, int id, int minutes, const char* reason) {
    frame f = {.size = 0};

    if (!openrac_staff_manages(own_role()) || id <= 0 || !good_text(reason, 128, 0)
        || !good_length(minutes)) {
        return 0;
    }

    put_u8(&f, operation);
    put_i32(&f, id);
    put_i32(&f, minutes);
    put_text(&f, reason);

    return send(PACKET_ADMIN, &f);
}

int openrac_staff_edit(int id, int minutes, const char* reason) {
    return change(EDIT, id, minutes, reason);
}

int openrac_staff_lift(int id, const char* reason) {
    return change(LIFT, id, 0, reason);
}

static int is_code(const char* code) {
    return strlen(code) == 6 && strspn(code, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") == 6;
}

int openrac_staff_close(const char* code, const char* reason) {
    frame f = {.size = 0};

    if (!openrac_staff_manages(own_role()) || !is_code(code) || !good_text(reason, 128, 0)) {
        return 0;
    }

    put_u8(&f, CLOSE);
    put_text(&f, code);
    put_text(&f, reason);

    return send(PACKET_ADMIN, &f);
}

int openrac_staff_broadcast(const char* text) {
    frame f = {.size = 0};

    if (!openrac_staff_manages(own_role()) || !good_text(text, 256, 0)) {
        return 0;
    }

    put_u8(&f, BROADCAST);
    put_text(&f, text);

    return send(PACKET_ADMIN, &f);
}

static int read_game(reader* r, openrac_staff_row* row) {
    if (!read_text(r, row->code, sizeof row->code, 0) || !is_code(row->code)
        || !read_text(r, row->player, sizeof row->player, 0) || !read_text(r, row->text, 65, 1)
        || r->n < 3) {
        return 0;
    }

    row->players = openrac_net_read_u8(r);
    row->capacity = openrac_net_read_u8(r);
    row->allowed = openrac_net_read_u8(r);

    return row->allowed <= 1 && row->players >= 1 && row->players <= row->capacity
           && row->capacity <= 24;
}

static int read_report(reader* r, openrac_staff_row* row) {
    if (r->n < 4 || (row->id = openrac_net_read_i32(r)) <= 0
        || !read_text(r, row->author, sizeof row->author, 0)
        || !read_text(r, row->player, sizeof row->player, 0) || !r->n
        || openrac_staff_reason(row->reason = openrac_net_read_u8(r)) == NULL
        || !read_text(r, row->text, sizeof row->text, 1) || r->n < 3) {
        return 0;
    }

    row->accuracy = openrac_net_read_u8(r);
    row->lines = openrac_net_read_u8(r);
    row->samples = openrac_net_read_u8(r);

    return row->accuracy <= 100 && row->lines <= PROOFS_MOST && row->samples <= 1;
}

static int read_ban(reader* r, openrac_staff_row* row) {
    if (r->n < 5 || (row->id = openrac_net_read_i32(r)) <= 0
        || (row->kind = openrac_net_read_u8(r)) > OPENRAC_STAFF_BAN_ADDRESS
        || !read_text(r, row->player, sizeof row->player, 0)
        || !read_text(r, row->author, sizeof row->author, 0) || !read_text(r, row->text, 129, 0)
        || r->n < 5) {
        return 0;
    }

    row->seconds = openrac_net_read_i32(r);
    row->allowed = openrac_net_read_u8(r);

    return row->seconds >= -1 && row->allowed <= 1;
}

/* A page is shown whole or not at all. */
static int read_list(int list, reader r) {
    struct page page = {.loaded = 1};

    if (r.n < 4 || !may_read(list)) {
        return 0;
    }

    page.number = openrac_net_read_u16(&r);
    page.more = openrac_net_read_u8(&r);
    page.count = openrac_net_read_u8(&r);

    if (page.more > 1 || page.count > OPENRAC_STAFF_PAGE) {
        return 0;
    }

    for (int i = 0; i < page.count; i++) {
        openrac_staff_row* row = &page.rows[i];

        if (!(list == OPENRAC_STAFF_GAMES     ? read_game(&r, row)
              : list == OPENRAC_STAFF_REPORTS ? read_report(&r, row)
                                              : read_ban(&r, row))) {
            return 0;
        }
    }

    if (r.n) {
        return 0;
    }

    staff.pages[list - 1] = page;

    return 1;
}

/* A line of chat kept with a report: the CHAT2 frame its reader got. */
static int read_proof(reader line, char out[129], int32_t* sender) {
    if (openrac_net_read_u8(&line) != PACKET_CHAT2 || (*sender = openrac_net_read_i32(&line)) <= 0
        || openrac_net_read_u8(&line) > 2) {
        return 0;
    }

    const int quick = openrac_net_read_u8(&line);

    openrac_net_read_i32(&line);

    if (quick == 1 && line.n == 1 && line.p[0] < 8) {
        snprintf(out, 129, "%s", mp_text_quick(openrac_game_language, line.p[0]));
        return 1;
    }

    return !quick && mp_text_clean(out, line.p, line.n, 0);
}

/* A sample of a player in a match, in the words of openrac/mp_evidence.h. */
static int read_sample(reader* r, openrac_report_sample* out, int before) {
    out->age_ms = openrac_net_read_u16(r);
    out->x = (float)openrac_net_read_u16(r) / 64.0f;
    out->y = (float)openrac_net_read_u16(r) / 64.0f;
    out->z = (float)openrac_net_read_u16(r) / 64.0f;

    const int16_t health = (int16_t)openrac_net_read_u16(r);

    out->has_health = health != INT16_MIN;
    out->health = out->has_health ? (float)health / 100.0f : 0;
    out->weapon = openrac_net_read_u8(r);
    out->vehicle = openrac_net_read_u8(r);
    out->context = openrac_net_read_u8(r);
    out->flags = openrac_net_read_u8(r);
    out->ammo_mask = openrac_net_read_u16(r);
    out->interval_ms = openrac_net_read_u16(r);
    out->damage = openrac_net_read_u8(r);
    out->damage_weapon = openrac_net_read_u8(r);

    return out->age_ms < before;
}

static int read_detail(reader r) {
    static openrac_report_detail next;

    memset(&next, 0, sizeof next);

    if (!may_read(OPENRAC_STAFF_REPORTS) || r.n < 19 || (next.id = openrac_net_read_i32(&r)) <= 0
        || (next.observer = openrac_net_read_i32(&r)) < 0
        || (next.subject = openrac_net_read_i32(&r)) <= 0 || next.observer == next.subject) {
        return 0;
    }

    next.generation = openrac_net_read_i32(&r);
    next.slot = openrac_net_read_u8(&r);
    next.traffic = openrac_net_read_u8(&r);

    if (next.traffic > COUNT(next.traffic_ms) || r.n < 2u * (unsigned)next.traffic + 1
        || (next.generation ? next.slot >= 24 : next.slot != 255)) {
        return 0;
    }

    for (int i = 0; i < next.traffic; i++) {
        next.traffic_ms[i] = (uint16_t)openrac_net_read_u16(&r);
    }

    if ((next.count = openrac_net_read_u8(&r)) > PROOFS_MOST) {
        return 0;
    }

    for (int i = 0; i < next.count; i++) {
        if (r.n < 6 || (next.chat_ms[i] = openrac_net_read_i32(&r)) < 0) {
            return 0;
        }

        const size_t size = (size_t)openrac_net_read_u16(&r);

        if (size < 12 || size > r.n || !read_proof((reader){r.p, size}, next.chat[i], &next.sender[i])) {
            return 0;
        }

        r.p += size;
        r.n -= size;
    }

    if (!r.n || (next.samples = openrac_net_read_u8(&r)) > COUNT(next.state)
        || !!next.samples != !!next.generation || r.n != 20u * (unsigned)next.samples) {
        return 0;
    }

    for (int i = 0, before = 60001; i < next.samples; before = next.state[i++].age_ms) {
        if (!read_sample(&r, &next.state[i], before)) {
            return 0;
        }
    }

    if (next.id == staff.asked) {
        staff.detail = next;
    }

    return 1;
}

/* ---- What was done to this player ---- */

static const char* sanction_name(int kind) {
    switch (kind) {
        case OPENRAC_STAFF_KICK:
            return "Kicked";
        case OPENRAC_STAFF_MUTE_CHAT:
            return "Chat muted";
        case OPENRAC_STAFF_MUTE_VOICE:
            return "Voice muted";
        case OPENRAC_STAFF_BAN_KEY:
            return "Banned";
        case OPENRAC_STAFF_BAN_DEVICE:
            return "Device banned";
        case OPENRAC_STAFF_BAN_NETWORK:
            return "Network banned";
        case OPENRAC_STAFF_RENAME:
            return "Change your name under PROFILE";
        case OPENRAC_STAFF_TEAM:
            return "Team changed";
        case OPENRAC_STAFF_BAN_ADDRESS:
            return "Address banned";
        case OPENRAC_STAFF_CLOSE:
            return "Game closed";
        default:
            return NULL;
    }
}

/* What is left of it, to follow its name. */
static void say_length(char* out, size_t size, const openrac_staff_sanction* item) {
    const int minutes = (int)(((int64_t)item->seconds + 59) / 60);

    if (item->game_only) {
        snprintf(out, size, "%s", openrac_say(" until this game ends"));
    } else if (item->seconds < 0) {
        snprintf(out, size, "%s", openrac_say(" for ever"));
    } else if (item->seconds == 0) {
        out[0] = 0;
    } else if (minutes <= 120) {
        openrac_say_count(out, size, minutes, " for {0} min", " for {0} min", NULL);
    } else if (minutes <= 2880) {
        openrac_say_count(out, size, (minutes + 59) / 60, " for {0} hour", " for {0} hours", NULL);
    } else {
        openrac_say_count(out, size, (minutes + 1439) / 1440, " for {0} day", " for {0} days", NULL);
    }
}

/* The site an appeal goes to: only its name is shown, and only of a secure address. */
static int read_domain(const char* appeal, char out[257]) {
    static const char LETTERS[] =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-:[]";

    out[0] = 0;

    if (!appeal[0]) {
        return 1;
    }

    if (strncmp(appeal, "https://", 8) != 0) {
        return 0;
    }

    const size_t length = strcspn(appeal + 8, "/?#");

    if (!length || length != strspn(appeal + 8, LETTERS)) {
        return 0;
    }

    memcpy(out, appeal + 8, length);
    out[length] = 0;

    return 1;
}

static int read_sanction(reader r) {
    openrac_staff_sanction item = {0};
    char appeal[257];

    if (r.n < 6) {
        return 0;
    }

    item.kind = openrac_net_read_u8(&r);

    const int flags = openrac_net_read_u8(&r);

    item.game_only = flags & 1;
    item.closing = flags >> 1 & 1;
    item.seconds = openrac_net_read_i32(&r);

    if (sanction_name(item.kind) == NULL || flags > 3 || item.seconds < -1
        || !read_text(&r, item.author, sizeof item.author, 0)
        || !read_text(&r, item.reason, sizeof item.reason, 0)
        || !read_text(&r, appeal, sizeof appeal, 1) || r.n || !read_domain(appeal, item.domain)) {
        return 0;
    }

    memmove(staff.sanctions + 1, staff.sanctions, (SANCTIONS - 1) * sizeof item);
    memmove(staff.ends + 1, staff.ends, (SANCTIONS - 1) * sizeof staff.ends[0]);
    staff.sanctions[0] = item;
    staff.ends[0] = item.seconds > 0 ? openrac_net_ms() + (int64_t)item.seconds * 1000 : 0;
    staff.sanction_count += staff.sanction_count < SANCTIONS;
    staff.sanctioned = 1;

    /* An older server says no more about a voice mute than this. */
    if (item.kind == OPENRAC_STAFF_MUTE_VOICE && !item.closing
        && !openrac_online.voice.mute_received) {
        if (item.game_only) {
            openrac_online.voice.game_muted = item.seconds != 0;
        } else {
            openrac_online.voice.mute_until = item.seconds < 0 ? -1 : staff.ends[0];
        }
    }

    return 1;
}

const openrac_staff_sanction* openrac_staff_sanction_at(int index) {
    if (index < 0 || index >= staff.sanction_count) {
        return NULL;
    }

    if (staff.ends[index]) {
        const int64_t left = staff.ends[index] - openrac_net_ms();

        staff.sanctions[index].seconds = left > 0 ? (int)((left + 999) / 1000) : 0;
    }

    return &staff.sanctions[index];
}

int openrac_staff_sanctioned(char* out, size_t size, int* closing) {
    const openrac_staff_sanction* item = openrac_staff_sanction_at(0);
    char length[64];

    if (!staff.sanctioned || item == NULL) {
        return 0;
    }

    staff.sanctioned = 0;
    *closing = item->closing;
    say_length(length, sizeof length, item);
    /* The reason is somebody's own words, or one of openrac_staff_reason's. */
    openrac_say_with(
        out,
        size,
        item->domain[0] ? "{0}{1}. Reason: {2}. By {3}. Appeal at {4}"
                        : "{0}{1}. Reason: {2}. By {3}.",
        (const char* const[]){openrac_say(sanction_name(item->kind)),
                              length,
                              openrac_say(item->reason),
                              item->author,
                              item->domain,
                              NULL}
    );

    return 1;
}

int openrac_staff_answer(void) {
    const int answer = staff.answer;

    staff.answer = 0;

    return answer;
}

int openrac_staff_team(void) {
    const int team = staff.team;

    staff.team = -1;

    return team;
}

/* ---- Proof of what was said ---- */

/* An older line of a chat room (ROOMS 2) comes with the receipt of the CHAT2 it once was, whose
 * frame is written again: the packet, the sender, the lobby's channel, the format, the number and
 * the text. */
static void capture_older(reader r) {
    char name[129];
    uint8_t* raw = staff.pending.raw;

    if (r.n < 6 || openrac_net_read_u8(&r) != 2) {
        return;
    }

    openrac_net_read_u8(&r); /* the room */
    raw[0] = PACKET_CHAT2;
    memcpy(raw + 1, r.p, 4);
    r.p += 4;
    r.n -= 4;

    if (!openrac_net_read_field(&r, name, sizeof name) || r.n < 14
        || r.n - 13 > sizeof staff.pending.raw - 11) {
        return;
    }

    const uint8_t* after = r.p + 8; /* past the account */

    raw[5] = 0;
    raw[6] = after[4];
    memcpy(raw + 7, after, 4);
    memcpy(raw + 11, after + 5, r.n - 13);
    staff.pending.length = (int)(r.n - 13) + 11;
}

void openrac_staff_capture(int packet, reader body) {
    if (!staff.pending.sender) {
        return;
    }

    if (packet == PACKET_ROOMS) {
        capture_older(body);
    } else if (
        (packet == PACKET_CHAT2 || packet == PACKET_WHISPER) && body.n < sizeof staff.pending.raw
    ) {
        staff.pending.raw[0] = (uint8_t)packet;
        memcpy(staff.pending.raw + 1, body.p, body.n);
        staff.pending.length = (int)body.n + 1;
    }
}

int openrac_staff_replayed(int32_t sender, int32_t message) {
    if (!staff.pending.sender || staff.pending.sender != sender
        || staff.pending.message != message) {
        return 0;
    }

    for (int i = 0; i < SHOWN_LINES; i++) {
        const struct proof* line = &staff.shown[i];

        if (line->sender == sender && line->message == message
            && memcmp(line->receipt, staff.pending.receipt, PROOF_BYTES) == 0) {
            staff.pending.sender = 0;
            return 1;
        }
    }

    return 0;
}

void openrac_staff_delivered(int32_t sender, int32_t message) {
    if (sender > 0 && staff.pending.sender == sender && staff.pending.message == message) {
        staff.shown[staff.next++ % SHOWN_LINES] = staff.pending;
    }

    staff.pending.sender = 0;
}

/* ---- The packets ---- */

/* PARTY_ROLES, PARTY_EVIDENCE and PARTY_RECEIPT, their opcode first. */
static int party_packet(reader r) {
    const int operation = r.n ? openrac_net_read_u8(&r) : -1;

    switch (operation) {
        case PARTY_ROLES:
            read_roles(r);
            return 1;
        case PARTY_EVIDENCE:
            if (r.n == 8 + PROOF_BYTES) {
                staff.pending.length = 0;
                staff.pending.received = openrac_net_ms();
                staff.pending.sender = openrac_net_read_i32(&r);
                staff.pending.message = openrac_net_read_i32(&r);
                memcpy(staff.pending.receipt, r.p, PROOF_BYTES);
            }

            return 1;
        case PARTY_RECEIPT:
            if (r.n == 2) {
                staff.answer = r.p[1] ? 1 : -1;
            }

            return 1;
        default:
            return 0;
    }
}

static void read_team(reader r) {
    const openrac_server_link* link = openrac_server_link_now();
    char code[8];

    if (openrac_net_read_field(&r, code, sizeof code) && r.n == 1 && r.p[0] <= 1 && link->in_room
        && !link->match_started && strcmp(link->code, code) == 0) {
        staff.team = r.p[0];
    }
}

static void read_voice_mute(reader r) {
    if (r.n != 4) {
        return;
    }

    const int seconds = openrac_net_read_i32(&r);

    openrac_online.voice.mute_received = 1;
    openrac_online.voice.game_muted = 0;
    openrac_online.voice.mute_until =
        seconds > 0 ? openrac_net_ms() + (int64_t)seconds * 1000 : seconds;
}

int openrac_staff_packet(int packet, reader r) {
    if (packet == PACKET_SANCTION) {
        /* One that ends the connection can come before the login. */
        read_sanction(r);
        return 1;
    }

    if (packet == PACKET_ADMIN) {
        const int operation = r.n ? openrac_net_read_u8(&r) : -1;

        /* After a lost link this comes before the login as well. */
        if (operation == VOICE_MUTE) {
            read_voice_mute(r);
        } else if (!available()) {
            return 1;
        } else if (operation == ACT && r.n == 1) {
            staff.answer = r.p[0] ? 1 : -1;
        } else if (operation >= OPENRAC_STAFF_REPORTS && operation <= OPENRAC_STAFF_BANS) {
            read_list(operation, r);
        } else if (operation == TEAM) {
            read_team(r);
        } else if (operation == DETAIL) {
            read_detail(r);
        }

        return 1;
    }

    return packet == PACKET_PARTY && openrac_server_link_now() != NULL && party_packet(r);
}

void openrac_staff_opened(void) {
    /* What was done to this player stays: it can be why the last link ended. */
    memset(staff.people, 0, sizeof staff.people);
    memset(staff.shown, 0, sizeof staff.shown);
    staff.issuer[0] = 0;
    staff.game_mutes = staff.answer = 0;
    staff.pending.sender = 0;
    staff.next = 0;
    staff.team = -1;
    forget_pages();
    openrac_social_reset_peers();
}
