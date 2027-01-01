/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The OpenRAC server's wire as every game speaks it (OpenRAC/Server README, "Wire format"; layer 1
 * of port/game/rac3-pal/docs/MP_PROTOCOL.md): the packets, their opcodes, the refusals and the
 * capability bits. What a game puts inside a relay is its own. */
#ifndef OPENRAC_NET_WIRE_H
#define OPENRAC_NET_WIRE_H

enum {
    PACKET_HELLO,
    PACKET_PARTY,
    PACKET_CHAT,
    PACKET_DATA,
    PACKET_ERROR,
    PACKET_TIME,
    PACKET_UDP,
    PACKET_RELAY,
    PACKET_REGIONS,
    PACKET_REGISTER,
    PACKET_UI,
    PACKET_HUB,
    PACKET_SERVERS,
    PACKET_ACCOUNT,
    PACKET_STATS,
    PACKET_INTEGRITY,
    PACKET_STATUS, /* The launcher probes a separate TLS connection before login. */
    PACKET_CHAT2,
    PACKET_CARD,
    PACKET_ROSTER,
    PACKET_SECURE_UDP,
    PACKET_VOICE_ROSTER,
    PACKET_RELAY_STATE,
    PACKET_STATE_GENERATION,
    PACKET_PING,
    PACKET_RESULTS,
    PACKET_ROOMS = 26,
    PACKET_WHISPER = 27,
    PACKET_ADMIN = 28,
    PACKET_SANCTION = 29,
    PACKET_INVITE = 30,
    PACKET_REPORT = 31,
    PACKET_MAPS = 32 /* Custom maps (mp_custom_map.c): silent before the server's offer. */
};

enum {
    RESULTS_START,
    RESULTS_CHECKPOINT,
    RESULTS_FINAL,
    RESULTS_SIGNED_RESULT,
    RESULTS_ACK,
    RESULTS_INDEX
};

enum {
    PARTY_CREATE,
    PARTY_JOIN,
    PARTY_LEAVE,
    PARTY_INFO,
    PARTY_JOINED,
    PARTY_LEFT,
    PARTY_END,
    PARTY_FIND,
    PARTY_LIST,
    PARTY_HOST_CHANGED,
    PARTY_RESUME,
    PARTY_KICK,
    PARTY_KICKED,
    PARTY_ADVERT,
    PARTY_SLOTS,
    PARTY_STATE,
    PARTY_LOADING,
    PARTY_CREATE2,
    PARTY_JOIN2,
    PARTY_LIST2,
    PARTY_CHANNEL2,
    PARTY_RESERVED,
    PARTY_ACTION,
    PARTY_RECEIPT,
    PARTY_EVIDENCE,
    PARTY_ROLES,
    PARTY_RULES /* what the room takes, after PARTY_INFO: the devices' bits */
};

/* PACKET_UI's opcodes (OpenRAC/Server README, "Lobby screens"): the lobby screens' description. */
enum {
    UI_GET,
    UI_DESCRIPTION,
    UI_ACTION,
    UI_NOTICE
};

/* The newest schema of a description these menus read (mpui::SCHEMA_VERSION), told with UI_GET. */
#define UI_SCHEMA 3

/* PACKET_SERVERS's opcodes: the hub's live list of game servers, every one then each change. */
enum {
    SERVERS_WATCH,
    SERVERS_ADDED,
    SERVERS_CHANGED,
    SERVERS_REMOVED
};

/* PACKET_STATS's opcodes (between a client and the hub): the game's own ladder rows and career
 * bytes, which the hub keeps per game family without reading them. Each answers one Medius request
 * of the game, one to one (OpenRAC/Server README, "Stats and ladders"). */
enum {
    STATS_TOTALS,
    STATS_LADDER_WRITE,
    STATS_LADDER_READ,
    STATS_LADDER_PAGE,
    STATS_LADDER_POSITION,
    STATS_CAREER_WRITE,
    STATS_CAREER_READ
};

#define LIST_ADVERTS 1
#define FEATURE_KICK 1     /* server removes a session and announces LEFT */
#define FEATURE_REGIONS 16 /* the UDP offer's bit: the server answers PACKET_REGIONS */
#define FEATURE_UI 32      /* the UDP offer's bit: the server answers PACKET_UI */

#define FEATURE_KEYS 128   /* The service issues a fresh login challenge over TLS. */
#define FEATURE_SERVERS 64 /* the UDP offer's bit: a hub (log in, the game servers' list) */

#define RELAY_PROTOCOL 1
#define CLIENT_RESUMES 1 /* A dropped connection can reclaim its seat. */
#define CLIENT_SLOTS 2   /* PACKET_HELLO's client bit: send PARTY_SLOTS (the room's stable slots) */
#define CLIENT_KEEPS_ALIVE                                                                         \
    4                       /* PACKET_HELLO's client bit: this client sends PACKET_TIME every 2 s */
#define CLIENT_EXTENDED 128 /* A u32 after the mod declaration on either connection. */
#define EXT_SECURE_UDP 1
#define EXT_VOICE 2
#define EXT_RELAY_STATE 4
#define EXT_PING 8
#define EXT_RESULTS 16
/* Bit 4 (16) already belongs to signed results, so room policies take bit 5. */
#define EXT_FILTERS 32
/* Structured operator notices (kind and action after the text), game link only, with CLIENT_CHAT. */
#define EXT_NOTICES 64
#define EXT_ROOMS 128
#define EXT_ADMIN 256
#define EXT_INVITES 512
#define EXT_FAIRPLAY                                                                               \
    0x400 /* What a player saw of others, and whether he is there (PACKET_INTEGRITY). */
#define EXT_SCORE_PING 0x800
#define EXT_QUICK_MATCH 0x4000
#define OFFER_QUICK_MATCH 128
#define EXT_MODERATOR 0x1000 /* Read MP_MODERATOR in the rosters EXT_ADMIN extends. */
#define EXT_VOICE_MUTE 0x2000
#define EXT_STATE_REPEAT 0x8000 /* Movement datagrams repeat what is not confirmed. */
#define EXT_MAPS 0x10000      /* Custom maps, game link only. Constant, as a resume compares it. */
#define EXT_LATE_JOIN 0x20000 /* Joins a running match its host opened. */
#define EXT_BOTS 0x40000      /* May bring bots into its room. */
#define EXT_STATE_COMPACT 0x80000 /* The short form of those datagrams (openrac/net_state.h). */
#define EXT_CAMPAIGN 0x100000     /* Rooms that play Deadlocked's campaign together. */
#define EXT_ROOM_RULES 0x200000   /* Reads PARTY_RULES. */
#define OFFER_ROOMS 16
#define OFFER_INVITES 32
#define OFFER_RECONNECT 64
#define OFFER_FILTERS 2
#define OFFER_LOCKED 4
#define OFFER_NOTICES 8     /* The final game offer byte's acknowledgement of EXT_NOTICES. */
#define CLIENT_POLICY 32    /* Read the policy commitment after the resume token. */
#define CLIENT_CHAT 64      /* Read the final offer byte after any policy commitment. */
#define CLIENT_INTEGRITY 16 /* Accept server challenges only on the game link. */
#define CLIENT_KEYS 8       /* Signed proofs and unranked guest logins. */
#define OFFER_CHAT 1        /* Bit zero of the final game offer byte. */
#define OFFER_RESUME_BYTES 8
#define OFFER_POLICY_BYTES (2 + 64) /* String length and hexadecimal policy digest. */
#define KEEP_ALIVE_MS 2000          /* active clients also use this interval during loads */
/* The hub drops no quiet client; this keeps routers' state, within its request budget. */
#define HUB_KEEP_ALIVE_MS 30000

/* PACKET_ACCOUNT's opcodes. Keep the original password and token opcodes for old peers. */
enum openrac_net_account {
    ACCOUNT_LOGIN,
    ACCOUNT_LOGGED_IN,
    ACCOUNT_TOKEN,
    ACCOUNT_LOGOUT,
    ACCOUNT_BEGIN,
    ACCOUNT_CHALLENGE,
    ACCOUNT_PROOF,
    ACCOUNT_GUEST,
    ACCOUNT_IDENTITY,
    ACCOUNT_REPLY,
    ACCOUNT_BOT /* The ticket of a bot: Up Your Arsenal's mp_bot.h. */
};

/* PACKET_ERROR's reasons. */
enum openrac_net_error {
    ERROR_PARTY_NOT_FOUND,
    ERROR_PARTY_FULL,
    ERROR_ALREADY_IN_PARTY,
    ERROR_NOT_IN_PARTY,
    ERROR_NOT_HOST,
    ERROR_RESUME_REFUSED,
    ERROR_OTHER_GAME,
    ERROR_REGION_KEY,
    ERROR_HUB_FULL,
    HUB_ERROR_WRONG_PASSWORD,
    ERROR_INVALID_ACCOUNT,
    ERROR_SESSION_INVALID,
    ERROR_TRY_LATER,
    ERROR_NOT_LOGGED_IN,
    ERROR_MATCH_STARTED,
    ERROR_INCOMPATIBLE,
    ERROR_ALREADY_PLAYING,
    ERROR_MODS,
    ERROR_GAME_DATA,
    ERROR_ROOM_PASSWORD,
    ERROR_POLICY_CHANGED,
    ERROR_FILTERED,
    ERROR_SECURE_ONLY,
    ERROR_RESERVATION_EXPIRED,
    ERROR_ADDRESS_LIMIT
};

#endif
