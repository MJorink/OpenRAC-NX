/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the port's own Multiplayer tab asks of this game (openrac/mp_tab.h): the connection,
 * invitations, filters, and the staff's reports, games and bans. */
#include <stdio.h>
#include <string.h>

#include "../../common/lib/mp_filter_rows.h"
#include "mp_front_live.h"
#include "mp_net.h"
#include "openrac/game_host.h"
#include "openrac/mp_server.h"
#include "openrac/mp_tab.h"

static openrac_tab_link connection(void) {
    const struct mp_client* c = rac4_mp_client();
    openrac_tab_link out = {.server_ms = -1, .host_ms = -1, .udp = -1, .loss = -1.0};

    if (c == NULL || c->stream == NULL) {
        return out;
    }

    const char* protocol = openrac_transport_protocol(c->stream);
    const char* certificate = openrac_transport_certificate(c->stream);
    const char* key = openrac_transport_peer_key(c->stream);

    out.server_ms = c->clock.known ? (int)c->clock.rtt : -1;
    out.host_ms = openrac_server_host_ping();
    out.tls = openrac_transport_secure(c->stream);
    out.relay = c->state.granted;
    snprintf(out.protocol, sizeof out.protocol, "%s", protocol != NULL ? protocol : "");
    snprintf(out.certificate, sizeof out.certificate, "%s", certificate != NULL ? certificate : "");
    snprintf(out.server_key, sizeof out.server_key, "%s", key != NULL ? key : "");

    if (openrac_online.network != NULL) {
        uint64_t received = 0, expected = 0;
        const unsigned bits = openrac_online.network(&received, &expected);

        /* Set up, bound, movement echoed, movement supported, running. */
        out.udp = bits & 1u;
        out.bound = (bits & 2u) != 0;
        out.healthy = (bits & 4u) != 0;
        out.running = (bits & 16u) != 0;
        out.received = received;
        out.missing = expected > received ? expected - received : 0;
        out.loss = expected != 0 ? 100.0 * (double)out.missing / (double)expected : -1.0;
    }

    return out;
}

static int invitation(int index, openrac_tab_invite* out) {
    int count;
    const openrac_server_invitation* list = openrac_server_invitations(&count);
    struct mp_advert game;

    if (index < 0 || index >= count) {
        return 0;
    }

    /* The newest first. */
    const openrac_server_invitation* from = &list[count - 1 - index];

    *out = (openrac_tab_invite){.id = from->id,
                                .seconds = from->seconds_left,
                                .players = from->players,
                                .capacity = from->capacity};
    snprintf(out->name, sizeof out->name, "%s", from->from.name);

    if (mp_advert_read(&game, from->advert, from->advert_size)) {
        rac4_front_copy(
            out->map, sizeof out->map, rac4_front_map_name(rac4_front_map_of(game.level))
        );
        rac4_front_copy(out->mode, sizeof out->mode, rac4_front_mode_name(game.mode, 0));
    }

    return 1;
}

static int access(void) {
    const struct mp_client* c = rac4_mp_client();
    const int role = c != NULL ? openrac_staff_role(c->session) : OPENRAC_STAFF_PLAYER;

    return openrac_staff_manages(role)   ? OPENRAC_TAB_MANAGES
           : openrac_staff_reviews(role) ? OPENRAC_TAB_READS_REPORTS
                                         : 0;
}

/* The lengths the server takes, in minutes. */
static int length(int index, const char** label) {
    static const struct {
        int minutes;
        const char* label;
    } LENGTHS[] = {{10, "10 min"},    {60, "1 h"},        {1440, "1 day"},
                   {10080, "1 week"}, {43200, "30 days"}, {0, "For ever"}};
    const int limit = openrac_staff_limit();

    if (index < 0 || index >= (int)(sizeof LENGTHS / sizeof LENGTHS[0])) {
        return -1;
    }
    if (limit != 0 && (LENGTHS[index].minutes == 0 || LENGTHS[index].minutes > limit)) {
        return -1;
    }

    if (label != NULL) {
        *label = LENGTHS[index].label;
    }

    return LENGTHS[index].minutes;
}

static const char* address_warning(void) {
    return "Shared addresses can ban other players too, especially on mobile networks (CGNAT).";
}

static int item(int list, int index, openrac_tab_case* out) {
    const openrac_staff_row* row = openrac_staff_item(list, index);

    if (row == NULL) {
        return 0;
    }

    *out = (openrac_tab_case){.id = row->id,
                              .reason = row->reason,
                              .players = row->players,
                              .capacity = row->capacity,
                              .seconds = row->seconds,
                              .samples = row->samples,
                              .lines = row->lines,
                              .allowed = row->allowed};
    snprintf(out->player, sizeof out->player, "%s", row->player);
    snprintf(out->author, sizeof out->author, "%s", row->author);
    snprintf(out->code, sizeof out->code, "%s", row->code);
    snprintf(out->text, sizeof out->text, "%s", row->text);

    return 1;
}

void rac4_front_tab_open(void) {
    static const openrac_mp_tab SERVICES = {
        .connection = connection,
        .invitation = invitation,
        .answer = rac4_front_answer_invitation,
        .count = mp_filter_count,
        .name = mp_filter_name,
        .choice = mp_filter_choice,
        .value = mp_filter_value,
        .step = mp_filter_step,
        .reason = openrac_staff_reason,
        .issuer = openrac_staff_issuer,
        .report = openrac_staff_report,
        .powers = openrac_staff_powers,
        .game_mutes = openrac_staff_game_mutes,
        .length = length,
        .ip_warning = address_warning,
        .moderate = openrac_staff_act,
        .operator_access = access,
        .ask = openrac_staff_ask,
        .total = openrac_staff_count,
        .item = item,
        .evidence = openrac_staff_ask_detail,
        .detail = openrac_staff_detail,
        .review = openrac_staff_review,
        .edit = openrac_staff_edit,
        .lift = openrac_staff_lift,
        .close = openrac_staff_close,
        .broadcast = openrac_staff_broadcast,
    };

    openrac_online.tab = &SERVICES;
}
