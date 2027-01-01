/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Siege core events shared by the wide damage reader and DME's outgoing packet copy.
 * See MP_ROOMS.md section 4.4 for the two wire formats. */
#ifndef OPENRAC_RAC3_MP_CORE_H
#define OPENRAC_RAC3_MP_CORE_H

#include <stdint.h>
#include <string.h>

#include "openrac/guest.h"

/* The event header and the disc's attacker count (seen in game code: guber_event_receive,
 * base_core_net_event). The packet also has a class and channel byte. */
#define MP_CORE_HEADER 12u
#define MP_CORE_RETAIL 8u
#define MP_CORE_PACKET (2u + MP_CORE_HEADER)

/* Finds the core's variables by full UID, or returns zero for another map object.
 * `players` is the original player table of a loaded map. */
static inline gaddr mp_core_vars(gaddr players, uint32_t uid) {
    /* The type is the low nibble of the UID's last byte (seen in game code: guber_find). */
    if (!players || ((uid >> 24) & 15) != 7) {
        return 0;
    }

    /* The used lists follow the eight player pointers on both discs
     * (measured: rac3_mp_wide_test against mp_map_tables). */
    const gaddr lists = players + MP_CORE_RETAIL * sizeof(gaddr);
    gaddr object = GREF(gaddr, lists + 7 * sizeof(gaddr));

    /* Use mp_world.c's bound of 512 objects. Match the UID before reading the moby
     * (seen in game code: guber_find, guber_type7_create). */
    for (int i = 0; object && i < 512; i++) {
        /* The first word is the full UID, including the generation. */
        if (GREF(uint32_t, object) == uid) {
            const gaddr moby = GREF(gaddr, object + 0x18);

            /* Check the generator class before reading its variables
             * (seen in game code: mp_node_send_events, base_structure_update). */
            if (moby && GREF(uint16_t, moby + 0xAA) == 0x1C57) {
                return GREF(gaddr, moby + 0x68);
            }

            /* This UID belongs to a different script. */
            return 0;
        }

        object = GREF(gaddr, object + 0x0C);
    }

    return 0;
}

/* Prepares a channel 12 packet for peers that reject a wide kind 0. Returns zero to send
 * unchanged, one for a short terminal packet alone, two for that and a credit-only delta.
 * `packet` holds the DME copy, with room for a second packet immediately after `size` bytes. */
static inline int mp_core_packets(gaddr players, uint8_t* packet, unsigned size, unsigned width) {
    /* Older directed_size accepts these fixed script sizes at every width. */
    if (width <= MP_CORE_RETAIL || width == 12 || width == 13 || width == 16
        || size != MP_CORE_PACKET + width) {
        return 0;
    }

    /* Skip class and channel. Bits 0..9 are kind and count, followed by sender and delay
     * (seen in game code: guber_event_receive). The DME copy can be unaligned. */
    uint32_t header, uid;
    memcpy(&header, packet + 2, sizeof header);
    memcpy(&uid, packet + MP_CORE_PACKET - sizeof uid, sizeof uid);

    /* Other scripts can have the same length and kind. */
    if ((header & 0x3FF) != (width << 4) || !mp_core_vars(players, uid)) {
        return 0;
    }

    /* The eight original credits suffice for state 2 (seen in game code: base_core_net_event). */
    const uint32_t stamp = header & ~0x3FFu;

    header = stamp | (MP_CORE_RETAIL << 4);
    memcpy(packet + 2, &header, sizeof header);

    /* A second packet is needed only for a hit credited above slot seven. */
    for (unsigned slot = MP_CORE_RETAIL; slot < width; slot++) {
        /* Kind 1 adds credits even after destruction. Zero damage and low credits keep both
         * totals independent of delivery order (seen in game code: base_core_net_event). */
        if (packet[MP_CORE_PACKET + slot]) {
            uint8_t* extra = packet + size;

            memcpy(extra, packet, MP_CORE_PACKET);
            header = stamp | ((width + sizeof(float)) << 4) | 1;
            memcpy(extra + 2, &header, sizeof header);
            memset(extra + MP_CORE_PACKET, 0, sizeof(float) + MP_CORE_RETAIL);
            memcpy(
                extra + MP_CORE_PACKET + sizeof(float) + MP_CORE_RETAIL,
                packet + MP_CORE_PACKET + MP_CORE_RETAIL,
                width - MP_CORE_RETAIL
            );

            return 2;
        }
    }

    return 1;
}

#endif /* OPENRAC_RAC3_MP_CORE_H */
