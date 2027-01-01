/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The game's ladder rows and cosmetic career bytes
 * (LOBBY_LADDER_* and LOBBY_CAREER_STATS_* of the lobby, PACKET_STATS on the wire).
 *
 * Owns `stats`. The lobby hands requests here and mp_packets.c delivers the answers.
 * Verified ladders come from the hub or the current independent server. The launcher
 * keeps a player's cosmetic career bytes in the local encrypted profile. */

#include "mp_net_internal.h"
#include "openrac/player_login.h"

/* Only the launcher knows the independently selected ranking endpoint. */
static int selected_index;

/* A direct or hubless login has no hub connection. Only a server announcing
 * the index can answer the same read-only ladder requests locally. */
static int local_index(void) {
    return (net_login.direct || net_login.hubless) && srv.stream && srv.login == LOGIN_READY
           && srv.verified_index;
}

/* Medius knows the local player by session on a direct link. The signed
 * ladder uses the account authenticated by that session. */
static int32_t ladder_account(int32_t id) {
    return (local_index() || (selected_index && !hub.stream)) && id == mp_net_login_id()
               ? srv.account
               : id;
}

struct net_stats_state stats = {.budget = STATS_BURST};

/* Use the same account mapping and source precedence as a Medius ladder read. */
enum stats_source mp_net_stats_source(int32_t* account) {
    *account = 0;

    /* A guest never borrows the launcher's ranking identity. */
    if (net_login.account <= 0
        || (!mp_net_hub_logged_in() && !local_index()
            && !(selected_index && srv.stream && srv.login == LOGIN_READY))) {
        return STATS_NONE;
    }

    *account = ladder_account(mp_net_login_id());

    /* A new city may not have confirmed this account yet. */
    if (*account <= 0) {
        *account = 0;
        return STATS_NONE;
    }

    /* The launcher owns the selection, including failures. */
    if (selected_index) {
        return STATS_SELECTED;
    }

    return local_index() || hub.verified_index ? STATS_VERIFIED : STATS_RETAIL;
}

/* A local career read and the player's choice of ladder, owned by the launcher worker. */
typedef struct {
    unsigned generation;          /* The login that requested the read. */
    int32_t account;              /* Only the hub can supply a missing career. */
    int migrate;                  /* Whether the hub is available. */
    int selected;                 /* The launcher serves the ladder. */
    int loaded;                   /* Whether the career bytes are present. */
    int profile;                  /* Local, legacy or unreadable, as in net_stats_state. */
    uint8_t career[CAREER_BYTES]; /* The encrypted profile's cosmetic bytes. */
} ProfileRead;

/* Reads both local settings on the pipe worker. */
static void read_profile_settings(void* record) {
    ProfileRead* own_read = record;
    char answer[8];

    own_read->selected =
        openrac_player_social("index2", answer, sizeof answer) && !strcmp(answer, "1");
    own_read->loaded = openrac_player_career(own_read->career, 0);

    /* An empty career still belongs to a writable profile. Only guests can fall back on failure. */
    if (own_read->loaded >= 0) {
        own_read->profile = 1;
    } else {
        own_read->profile = openrac_player_signed() ? -1 : 0;
    }
}

/* Publishes only to the requesting account before Medius can ask for its stats. */
static void profile_ready(void* record) {
    const ProfileRead* own_read = record;

    /* Logout and a new login both retire earlier reads. */
    if (stats.generation != own_read->generation) {
        return;
    }

    stats.loading = 0;

    /* A failed write can close the authenticated link between the reply and this callback. */
    if (lobby.login_waiting
        && !(own_read->migrate ? mp_net_hub_logged_in() : srv.stream && srv.login == LOGIN_READY)) {
        mp_net_lobby_reply_login(M_LOGIN_FAILED);
        return;
    }

    selected_index = own_read->selected;
    stats.profile = own_read->profile;
    stats.career_known = own_read->loaded > 0;

    /* A device with no local profile imports the hub copy once. */
    if (stats.career_known) {
        memcpy(stats.career, own_read->career, sizeof stats.career);
    } else if (own_read->migrate && stats.profile >= 0) {
        mp_net_stats_ask(STATS_CAREER_READ, 0, 0, NULL, 0, own_read->account);
    }

    /* A late reply cannot complete a login that the game has already abandoned. */
    if (lobby.login_waiting) {
        mp_net_lobby_reply_login(M_SUCCESS);
    }
}

/* Starts the local profile read without delaying the server list or the network pump. */
void mp_net_profile_load(int32_t account, int migrate) {
    ProfileRead own_read =
        {.generation = ++stats.generation, .account = account, .migrate = migrate, .profile = -1};

    stats.ladder_known = 0;
    stats.career_known = 0;
    stats.saving = 0;
    stats.loading = 1;

    /* Treat an unavailable worker like an unreadable profile. */
    if (!openrac_player_post(read_profile_settings, profile_ready, &own_read, sizeof own_read)) {
        profile_ready(&own_read);
    }
}

/* A null request imports the hub copy without a Medius reply. */
static void store_career(const uint8_t* bytes, const uint8_t* req, const lobby_reply* reply);

/* The reply to the game's request W: from the hub's answer R (after the account id, which matched),
 * or a failure when R is NULL. */
static void stats_reply(const stats_request* w, reader* r) {
    /* The game may have joined the port's migration request while it was in flight. */
    if (w->cls == 0 || w->migration) {
        /* A previous login may still have a read on the wire. Retire its Medius wait too. */
        if (w->generation != stats.generation && !w->migration) {
            return;
        }

        /* Keep the encrypted career migration independent of the front end. */
        if (w->op != STATS_CAREER_READ) {
            mp_front_stats_reply(w, r);
            return;
        }

        /* Only a career read that the hub answered carries the bytes. */
        if (r != NULL && w->generation == stats.generation && !stats.career_known) {
            memset(stats.career, 0, sizeof stats.career);
            memcpy(stats.career, r->p, r->n < CAREER_BYTES ? r->n : CAREER_BYTES);
            stats.career_known = 1;

            /* Import only a complete career into a writable profile. */
            if (stats.profile > 0 && r->n == CAREER_BYTES) {
                store_career(stats.career, NULL, NULL);
            }
        }

        /* Only a joined Medius request also needs a game callback. */
        if (!w->cls) {
            return;
        }
    }

    const lobby_reply* lr = mp_net_lobby_reply_of(w->cls, w->type);
    uint8_t reply[LOBBY_REPLY_MAX];

    /* Each kind of stats request has its own reply struct. */
    switch (w->op) {
        case STATS_LADDER_WRITE:
        case STATS_CAREER_WRITE:
            mp_net_lobby_start(reply, lr, w->req, r != NULL ? M_SUCCESS : M_SERVER_ERROR);

            /* A write the hub took is kept here, so the same data is not sent or read again. */
            if (r != NULL && w->op == STATS_CAREER_WRITE) {
                memcpy(stats.career, w->req + 0x26, CAREER_BYTES);
                stats.career_known = 1;
            } else if (r != NULL && get32(w->req + 0x18) == 0) {
                memcpy(stats.ladder, w->req + M_BODY, sizeof stats.ladder);
                stats.ladder_known = 1;
            }

            break;
        case STATS_LADDER_READ: { /* LOBBY_LADDER_STATS_READ_ANSWER: +0x1C the id, +0x20 Stats[100] */
            mp_net_lobby_start(reply, lr, w->req, r != NULL ? M_SUCCESS : M_SERVER_ERROR);
            put32(reply + M_BODY, get32(w->req + 0x18));

            /* A failed read leaves the reply's stats zero. */
            if (r != NULL) {
                mp_net_rd_i32(r); /* the ladder type */
                const int count = mp_net_rd_u8(r);

                /* The hub may send more or fewer values than the reply holds; the extra ones are
                 * read and dropped. */
                for (int k = 0; k < count; k++) {
                    const int32_t v = mp_net_rd_i32(r);

                    /* Only the values the reply has room for are kept. */
                    if (k < LADDER_VALUES) {
                        put32(reply + 0x20 + 4 * k, v);
                    }
                }
            }

            break;
        }
        case STATS_LADDER_POSITION: { /* LOBBY_LADDER_POSITION_ANSWER: +0x1C position, +0x20 total */
            const int32_t position = r != NULL ? mp_net_rd_i32(r) : 0;
            const int32_t total = r != NULL ? mp_net_rd_i32(r) : 0;
            mp_net_lobby_start(
                reply,
                lr,
                w->req,
                r == NULL      ? M_SERVER_ERROR
                : position > 0 ? M_SUCCESS
                               : M_NO_RESULT
            );
            put32(reply + M_BODY, position);
            put32(reply + 0x20, total);
            break;
        }
        case STATS_LADDER_PAGE: { /* LOBBY_LADDER_PAGE_ENTRY records: +0x1C position, +0x20 the value
                                   * sorted by, +0x24 AccountID, +0x28 AccountName, +0x1D4 EndOfList */
            const int index = get32(w->req + 0x18);
            int count = 0;

            /* A failed read leaves the page empty. */
            if (r != NULL) {
                mp_net_rd_i32(r); /* the accounts on the ladder */
                count = mp_net_rd_u8(r);
            }

            /* Each account on the page becomes one record, the last one marked EndOfList. */
            for (int i = 0; i < count; i++) {
                int32_t values[LADDER_VALUES] = {0};
                char name[33];

                mp_net_lobby_start(reply, lr, w->req, M_SUCCESS);
                put32(reply + M_BODY, mp_net_rd_i32(r));
                mp_net_rd_i32(r);
                put32(reply + 0x24, mp_net_rd_i32(r));
                mp_net_rd_text(r, name, sizeof name);
                put_text(reply + 0x28, name, 32);
                const int n = mp_net_rd_u8(r);

                /* The hub may send more or fewer values than the ladder holds; the extra ones are
                 * read and dropped. */
                for (int k = 0; k < n; k++) {
                    const int32_t v = mp_net_rd_i32(r);

                    /* Only the values the ladder has room for are kept. */
                    if (k < LADDER_VALUES) {
                        values[k] = v;
                    }
                }

                put32(reply + 0x20, index >= 0 && index < LADDER_VALUES ? values[index] : 0);
                put32(reply + lr->size - 4, i == count - 1);
                mp_net_lobby_push(lr->reply_cls, lr->reply_type, reply, lr->size);
            }

            /* A page with records is complete; an empty one is answered below with no result. */
            if (count > 0) {
                return;
            }

            mp_net_lobby_start(reply, lr, w->req, r != NULL ? M_NO_RESULT : M_SERVER_ERROR);
            put32(reply + lr->size - 4, 1);
            break;
        }
        case STATS_CAREER_READ: /* LOBBY_ACCOUNT_INFO_ANSWER: +0x1C AccountName, +0x48 Stats */
            mp_net_lobby_start(reply, lr, w->req, M_SUCCESS);

            /* The hub's answer has no name, so only this console's own account gets one. */
            if (w->account == net_login.account) {
                put_text(reply + M_BODY, net_login.name, 32);
            }

            /* A late legacy reply cannot replace a more recent encrypted copy. */
            if (w->account == net_login.account && stats.profile && stats.career_known) {
                memcpy(reply + 0x48, stats.career, CAREER_BYTES);
            } else if (r != NULL) {
                memcpy(reply + 0x48, r->p, r->n < CAREER_BYTES ? r->n : CAREER_BYTES);

                /* This account's own career bytes are kept, so the next read is answered here. */
                if (w->account == net_login.account) {
                    memset(stats.career, 0, sizeof stats.career);
                    memcpy(stats.career, r->p, r->n < CAREER_BYTES ? r->n : CAREER_BYTES);
                    stats.career_known = 1;
                }
            }

            break;
        default:
            return;
    }

    mp_net_lobby_push(lr->reply_cls, lr->reply_type, reply, lr->size);
}

/* A career upload retains the same MessageID and reply as a legacy write. */
typedef struct {
    stats_request request; /* The Medius request, or class zero for migration. */
    int saved;             /* Only the launcher can acknowledge the write. */
} CareerWrite;

/* Saves on the same worker as subsequent profile reads. */
static void save_career(void* record) {
    CareerWrite* write = record;

    /* LOBBY_CAREER_STATS_UPLOAD_REQUEST holds the career at byte 0x26. */
    write->saved = openrac_player_career(write->request.req + 0x26, 1) == 1;
}

/* A late acknowledgement may only update the profile that requested it. */
static void career_saved(void* record) {
    const CareerWrite* write = record;
    reader empty = {0};

    /* Logout retires the upload and its MessageID. */
    if (write->request.generation != stats.generation) {
        return;
    }

    --stats.saving;

    /* Only the game's uploads need a callback. */
    if (write->request.cls) {
        stats_reply(&write->request, write->saved ? &empty : NULL);
    } else if (!write->saved) {
        rac3_mp_log("[warning] rac3: career migration failed\n");
    }
}

static void store_career(const uint8_t* bytes, const uint8_t* req, const lobby_reply* reply) {
    CareerWrite write = {.request = {.generation = stats.generation, .op = STATS_CAREER_WRITE}};

    /* Copy only the career and the MessageID from the game's upload. */
    memcpy(write.request.req + 0x26, bytes, CAREER_BYTES);

    /* A repeated upload of the last saved copy needs no new request. */
    if (req) {
        write.request.cls = reply->cls;
        write.request.type = reply->type;
        memcpy(write.request.req, req, sizeof lobby.login);
        write.saved = stats.profile > 0 && !stats.saving && stats.career_known
                      && !memcmp(stats.career, bytes, CAREER_BYTES);
    }

    ++stats.saving;

    /* A profile that could not be read must never be overwritten. */
    if (write.saved || stats.profile <= 0
        || !openrac_player_post(save_career, career_saved, &write, sizeof write)) {
        career_saved(&write);
    }
}

/* Removes waiting request `i` and replies to the game from the hub's answer `r`, or with a failure
 * when `r` is NULL. */
static void stats_drop(int i, reader* r) {
    const stats_request w = stats.wait[i];

    memmove(
        &stats.wait[i], &stats.wait[i + 1], sizeof stats.wait[0] * (size_t)(stats.count - i - 1)
    );
    stats.count--;
    stats_reply(&w, r);
}

/* A selected ladder is read through the launcher. Keep the same deadline as a hub read. */
typedef struct {
    unsigned number;   /* Retired on timeout or logout. */
    char command[128]; /* The rank2 fields below in decimal. */
    char answer[8001]; /* At most 4000 bytes in hex and a terminator. */
} LadderRead;

/* The launcher validates complete rows and removes the account prefix. */
static void read_ladder(void* record) {
    LadderRead* request = record;

    /* An empty reply has no valid row or list terminator. */
    if (!openrac_player_social(request->command, request->answer, sizeof request->answer)) {
        request->answer[0] = 0;
    }
}

/* The queue may have moved or dropped the request during the read. */
static void ladder_ready(void* record) {
    const LadderRead* request = record;
    const char* answer = request->answer;
    int i = 0;

    /* No other request may receive this player's row. */
    while (i < stats.count && stats.wait[i].launcher != request->number) {
        ++i;
    }

    /* Logout or a timeout already answered the game. */
    if (i == stats.count) {
        return;
    }

    uint8_t data[4000];
    const char* digits = "0123456789abcdef";
    const size_t n = strlen(answer);
    if (n < 10 || n % 2 || strspn(answer, digits) != n) {
        stats_drop(i, NULL);
        return;
    }
    for (size_t j = 0; j < n; j += 2) {
        const char* high = strchr(digits, answer[j]);
        const char* low = strchr(digits, answer[j + 1]);
        data[j / 2] = (uint8_t)(16 * (high - digits) + (low - digits));
    }
    reader reply = {data, n / 2};
    stats_drop(i, &reply);
}

/* Saves the request number before posting, so even an immediate reply can find it. */
static void selected_ladder(int i) {
    stats_request* w = &stats.wait[i];
    const uint8_t* q = w->req;
    const int page = w->op == STATS_LADDER_PAGE;
    int column = page ? get32(q + 0x18) : get32(q + M_BODY);
    int order = page ? get32(q + M_BODY) : 0;
    if (w->op == STATS_LADDER_POSITION) {
        order = get32(q + 0x20);
    }
    const int first = page ? get32(q + 0x20) : 1;
    int size = page ? get32(q + 0x24) : 1;
    if (size > LADDER_PAGE_MAX) {
        size = LADDER_PAGE_MAX;
    }
    LadderRead request = {.number = ++stats.next_read};

    /* Zero belongs to reads that have not yet been posted. */
    if (!request.number) {
        request.number = ++stats.next_read;
    }

    w->launcher = request.number;
    snprintf(
        request.command,
        sizeof request.command,
        "rank2 %d %d %d %d %d %d",
        w->op,
        w->account,
        column < 0 || column >= LADDER_VALUES ? 0 : column,
        !!order,
        first > 0 ? first : 1,
        size > 0 ? size : 1
    );

    /* An unavailable launcher cannot be replaced with another ladder. */
    if (!openrac_player_post(read_ladder, ladder_ready, &request, sizeof request)) {
        stats_drop(i, NULL);
    }
}

/* Sends request W to the hub: the game family, then the opcode's fields. */
static void stats_send(stats_request* w) {
    const uint8_t* q = w->req;

    if (local_index()) {
        mp_net_srv_begin(PACKET_STATS, w->op);
    } else {
        mp_net_hub_begin(PACKET_STATS, w->op);
    }
    mp_net_srv_text(NET_FAMILY);

    /* Each opcode carries the fields of its own request struct. */
    switch (w->op) {
        case STATS_LADDER_WRITE: /* LadderType, Stats[100] */
            mp_net_srv_i32(get32(q + 0x18));
            mp_net_srv_u8(LADDER_VALUES);

            /* A ladder row is always sent whole. */
            for (int k = 0; k < LADDER_VALUES; k++) {
                mp_net_srv_i32(get32(q + M_BODY + 4 * k));
            }

            break;
        case STATS_LADDER_READ: /* AccountID, LadderType */
            mp_net_srv_i64(w->account);
            mp_net_srv_i32(get32(q + M_BODY));
            break;
        case STATS_LADDER_PAGE: { /* the value to sort by, the order, the first position, the page */
            const int index = get32(q + 0x18);
            const int32_t start = get32(q + 0x20);
            const int32_t page = get32(q + 0x24);
            /* The retail clan board has its own type. Medius player requests use zero. */
            mp_net_srv_i32(w->cls == 0 ? w->type : 0);
            mp_net_srv_u8(index >= 0 && index < LADDER_VALUES ? index : 0);
            mp_net_srv_u8(get32(q + M_BODY) != 0);
            mp_net_srv_i32(start < 1 ? 1 : start);
            mp_net_srv_u8(page < 1 ? 1 : page > LADDER_PAGE_MAX ? LADDER_PAGE_MAX : page);
            break;
        }
        case STATS_LADDER_POSITION: { /* AccountID, the value to sort by, the order */
            const int index = get32(q + M_BODY);
            mp_net_srv_i64(w->account);
            mp_net_srv_i32(0);
            mp_net_srv_u8(index >= 0 && index < LADDER_VALUES ? index : 0);
            mp_net_srv_u8(get32(q + 0x20) != 0);
            break;
        }
        case STATS_CAREER_WRITE: /* Stats[256] */
            mp_net_srv_bytes(q + 0x26, CAREER_BYTES);
            break;
        case STATS_CAREER_READ: /* the account */
            mp_net_srv_i64(w->account);
            break;
        default:
            break;
    }

    mp_net_srv_end();
    w->sent = 1;

    /* The request is logged only when OPENRAC_RAC3_NET_LOG asks for it. */
    if (mp_net_log()) {
        rac3_mp_log(
            "[info] rac3: online: stats request %d to %s (account %d)\n",
            w->op,
            local_index() ? "server" : "hub",
            w->account
        );
    }
}

/* Sends what the hub's budget allows, and fails what it left unanswered too long. */
void mp_net_stats_pump(void) {
    const int64_t now = mp_net_host_ms();

    /* The budget grows by STATS_PER_SECOND from the last call; the first call starts its clock. */
    if (stats.budget_ms != 0) {
        stats.budget += (double)(now - stats.budget_ms) * STATS_PER_SECOND / 1000.0;

        /* The budget holds at most a burst, as the hub allows. */
        if (stats.budget > STATS_BURST) {
            stats.budget = STATS_BURST;
        }
    }

    stats.budget_ms = now;

    /* Each waiting request is either given up, sent, or left for a later call. */
    for (int i = 0; i < stats.count;) {
        /* A request the hub left unanswered too long fails, so the game's reply does not wait
         * forever. */
        if (now - stats.wait[i].since_ms > STATS_GIVE_UP_MS) {
            rac3_mp_log(
                "[warning] rac3: online: no answer to stats request %d\n", stats.wait[i].op
            );
            stats_drop(i, NULL);
            continue;
        }

        /* A local read consumes one slot until it completes or times out. */
        if (stats.wait[i].launcher) {
            ++i;
            continue;
        }

        /* A failed selected read must never silently show another ladder. */
        const int op = stats.wait[i].op;
        if (selected_index && !stats.wait[i].sent && stats.budget >= 1.0 && op >= STATS_LADDER_READ
            && op <= STATS_LADDER_POSITION) {
            stats.budget -= 1.0;
            selected_ladder(i);
            continue;
        }

        /* A request not yet sent goes out while the budget has a whole request and the hub is
         * up. */
        if (!stats.wait[i].sent && stats.budget >= 1.0
            && (mp_net_hub_logged_in() || local_index())) {
            stats.budget -= 1.0;
            stats_send(&stats.wait[i]);
        }

        i++;
    }
}

/* Queues one of the game's stats requests (or, with CLS 0, the port's own read) for the hub. */
void mp_net_stats_ask(int op, int cls, int type, const uint8_t* req, size_t size, int32_t account) {
    /* Reuse an outstanding migration for the game's first read of the same career. */
    if (cls && op == STATS_CAREER_READ) {
        for (int i = 0; i < stats.count; ++i) {
            stats_request* asked_before = &stats.wait[i];

            /* Keep the original send time and budget charge, but answer this MessageID. */
            if (!asked_before->cls && asked_before->op == op && asked_before->account == account
                && asked_before->generation == stats.generation) {
                asked_before->migration = 1;
                asked_before->cls = cls;
                asked_before->type = type;
                asked_before->size =
                    size < sizeof asked_before->req ? size : sizeof asked_before->req;
                memcpy(asked_before->req, req, asked_before->size);
                return;
            }
        }
    }

    /* A full queue drops its oldest request, which the game then sees fail. */
    if (stats.count == STATS_WAITS) {
        stats_drop(0, NULL);
    }

    stats_request* w = &stats.wait[stats.count++];

    memset(w, 0, sizeof *w);
    w->generation = stats.generation;

    /* An index may be announced after login while a retail read is outstanding. */
    if (!cls && op != STATS_CAREER_READ) {
        int32_t own;
        w->source = mp_net_stats_source(&own);
    }

    w->op = op;
    w->cls = cls;
    w->type = type;
    w->account = account;
    w->since_ms = mp_net_host_ms();
    w->size = size < sizeof w->req ? size : sizeof w->req;

    /* Career migration needs only an account. */
    if (req != NULL) {
        memcpy(w->req, req, w->size);
    }

    mp_net_stats_pump();
}

/* The hub's answer of opcode OP: the oldest request it answers (an account's read: that account's). */
void mp_net_stats_answer(int op, reader* r) {
    int32_t account = 0;

    const int by_account =
        op == STATS_LADDER_READ || op == STATS_LADDER_POSITION || op == STATS_CAREER_READ;

    /* An answer to an account's read starts with the account it is about. */
    if (by_account) {
        /* This protocol admits only positive signed 32-bit account ids. */
        if (r->n < 8 || mp_net_rd_i32(r) != 0) {
            return;
        }

        account = mp_net_rd_i32(r);
    }

    /* The oldest sent request of this opcode is the one answered. */
    for (int i = 0; i < stats.count; i++) {
        /* An account's read is matched by its account as well. */
        if (stats.wait[i].sent && stats.wait[i].op == op
            && (!by_account || stats.wait[i].account == account)) {
            stats_drop(i, r);
            return;
        }
    }
}

/* The hub refused a stats request (ERROR_NOT_LOGGED_IN, ERROR_TRY_LATER): the oldest one sent. */
void mp_net_stats_refused(int reason) {
    /* The oldest sent request is the one refused. */
    for (int i = 0; i < stats.count; i++) {
        /* A request still waiting for the budget was not refused. */
        if (stats.wait[i].sent) {
            rac3_mp_log(
                "[warning] rac3: online: the hub refused stats request %d (reason %d)\n",
                stats.wait[i].op,
                reason
            );
            stats_drop(i, NULL);
            return;
        }
    }
}

/* Return 1 when we answered or queued a request. Return 0 for the default lobby reply. */
int mp_net_stats_request_from_game(int cls, int type, const uint8_t* req, size_t size) {
    const int request = cls << 8 | type;
    if (stats.profile && net_login.account > 0) {
        if (request == LOBBY_CAREER_STATS_UPLOAD_REQUEST && size >= 0x126) {
            store_career(req + 0x26, req, mp_net_lobby_reply_of(cls, type));
            return 1;
        }
        if (request == LOBBY_ACCOUNT_INFO_REQUEST && size >= 0x2C
            && get32(req + 0x28) == mp_net_login_id() && stats.career_known) {
            const lobby_reply* lr = mp_net_lobby_reply_of(cls, type);
            uint8_t reply[0x148];
            mp_net_lobby_start(reply, lr, req, M_SUCCESS);
            put_text(reply + M_BODY, net_login.name, 32);
            memcpy(reply + 0x48, stats.career, CAREER_BYTES);
            mp_net_lobby_push(lr->reply_cls, lr->reply_type, reply, lr->size);
            return 1;
        }
    }
    /* A local index serves ladder reads only. Never upload a career on a failed profile open. */
    if ((!mp_net_hub_logged_in() || stats.profile < 0)
        && (request == LOBBY_CAREER_STATS_UPLOAD_REQUEST
            || request == LOBBY_ACCOUNT_INFO_REQUEST)) {
        return 0;
    }
    if (!selected_index
        && ((!mp_net_hub_logged_in() && !local_index()) || net_login.account <= 0)) {
        return 0;
    }

    /* Each kind of stats request is checked, then answered here or queued for the hub. */
    switch (cls << 8 | type) {
        case LOBBY_LADDER_STATS_WRITE_REQUEST:
            /* The lobby's ordinary success reply satisfies func_00196510. A
             * client-written value must never shadow the verified ladder. */
            if (selected_index || hub.verified_index || local_index()) {
                return 0;
            }
            /* A short request is left to the lobby's default answer. */
            if (size < 0x1AC) {
                return 0;
            }

            /* A row the hub already has from this console is not sent again. */
            if (get32(req + 0x18) == 0 && stats.ladder_known
                && memcmp(stats.ladder, req + M_BODY, sizeof stats.ladder) == 0) {
                return 0; /* the hub has this row */
            }

            mp_net_stats_ask(STATS_LADDER_WRITE, cls, type, req, size, net_login.account);
            return 1;
        case LOBBY_CAREER_STATS_UPLOAD_REQUEST:
            /* A short request is left to the lobby's default answer. */
            if (size < 0x126) {
                return 0;
            }

            /* Career bytes the hub already has from this console are not sent again. */
            if (stats.career_known && memcmp(stats.career, req + 0x26, CAREER_BYTES) == 0) {
                return 0;
            }

            mp_net_stats_ask(STATS_CAREER_WRITE, cls, type, req, size, net_login.account);
            return 1;
        case LOBBY_LADDER_STATS_READ_REQUEST: {
            /* A short request is left to the lobby's default answer. */
            if (size < 0x20) {
                return 0;
            }

            const int32_t account = ladder_account(get32(req + 0x18));

            /* This account's own row, last written here, is answered without asking the hub. */
            if (!selected_index && !hub.verified_index && !local_index()
                && account == net_login.account && stats.ladder_known && get32(req + M_BODY) == 0) {
                const lobby_reply* lr = mp_net_lobby_reply_of(cls, type);
                uint8_t reply[0x1B0];

                mp_net_lobby_start(reply, lr, req, M_SUCCESS);
                put32(reply + M_BODY, account);
                memcpy(reply + 0x20, stats.ladder, sizeof stats.ladder);
                mp_net_lobby_push(lr->reply_cls, lr->reply_type, reply, lr->size);
                return 1;
            }

            mp_net_stats_ask(STATS_LADDER_READ, cls, type, req, size, account);
            return 1;
        }
        case LOBBY_LADDER_PAGE_REQUEST:
            /* A short request is left to the lobby's default answer. */
            if (size < 0x28) {
                return 0;
            }

            mp_net_stats_ask(STATS_LADDER_PAGE, cls, type, req, size, 0);
            return 1;
        case LOBBY_LADDER_POSITION_REQUEST:
            /* A short request is left to the lobby's default answer. */
            if (size < 0x24) {
                return 0;
            }

            mp_net_stats_ask(
                STATS_LADDER_POSITION, cls, type, req, size, ladder_account(get32(req + 0x18))
            );
            return 1;
        case LOBBY_ACCOUNT_INFO_REQUEST: {
            /* A short request is left to the lobby's default answer. */
            if (size < 0x2C) {
                return 0;
            }

            const int32_t account = get32(req + 0x28);

            /* A disc profile that never went online asks for account -1, which nobody has. The
             * lobby's empty reply is right, and the game does not wait STATS_GIVE_UP_MS for it. */
            if (account <= 0) {
                return 0;
            }

            /* This account's own career bytes, once known, are answered without asking the hub. */
            if (account == net_login.account && stats.career_known) {
                const lobby_reply* lr = mp_net_lobby_reply_of(cls, type);
                uint8_t reply[0x148];

                mp_net_lobby_start(reply, lr, req, M_SUCCESS);
                put_text(reply + M_BODY, net_login.name, 32);
                memcpy(reply + 0x48, stats.career, CAREER_BYTES);
                mp_net_lobby_push(lr->reply_cls, lr->reply_type, reply, lr->size);
                return 1;
            }

            mp_net_stats_ask(STATS_CAREER_READ, cls, type, req, size, account);
            return 1;
        }
        default:
            return 0;
    }
}

/* Every request waiting for the hub fails (the hub's link closed, or the account logged out). */
void mp_net_stats_forget(void) {
    stats.generation++;
    /* Each waiting request is failed in turn, so the game gets every reply it waits for. */
    while (stats.count > 0) {
        stats_drop(0, NULL);
    }

    stats.career_known = 0;
    stats.profile = 0;
    stats.saving = 0;
    stats.loading = 0;
    selected_index = 0;
    stats.ladder_known = 0;
}
