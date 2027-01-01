/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The online screens' pictures. The maps' are the disc's own loading screens (0x0054B378): 512
 * square, 32 bits a pixel, after a header of 16 bytes with the sides. They are read at half their
 * size, which is more than any place here shows. The strips, the plans and the red art are those of
 * the disc's multiplayer menus: one file of 73 pictures, each compressed. The campaign's planets and
 * heroes are files of their own, as its save and galaxy pages have them. The weapons' symbols are the
 * HUD's, which the game holds in memory. */
#include <stdlib.h>
#include <string.h>

#include "mp_front_live.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "textures.h"

/* The disc's table of contents, resident: a group's first sector, then its files' (sector, sectors). */
#define CONTENTS 0x001C2040u
#define SCREENS_START (CONTENTS + 0xC3CCu)
#define ART_FILE (CONTENTS + 0xC3D0u)
#define SCREENS (CONTENTS + 0xC3D8u)
#define SECTOR 2048u
/* The campaign's pictures, in the group of the menus. */
#define CAMPAIGN_START (CONTENTS + 0xB444u)
#define PLANET_BANNERS (CONTENTS + 0xB9E8u)
#define PLANET_GLOBES (CONTENTS + 0xBC90u)
#define PLANET_THUMBS (CONTENTS + 0xBF10u)
#define COOP_PAIR (CONTENTS + 0xC080u + 8u)
#define COOP_FACES (CONTENTS + 0xC3A8u + 8u)
#define PLANETS 16

#define SCREEN_HEADER 16u
#define SCREEN_SIDE 512
#define PHOTO_SIDE (SCREEN_SIDE / 2)
#define PHOTO_BYTES (4u * PHOTO_SIDE * PHOTO_SIDE)

#define ART_PICTURES 73
#define ART_PLACES 8u /* in the file: where each starts and how long it is */
#define PICTURE_HEADER 0x20u
#define PALETTE_BYTES 0x400u
#define ART_BYTES (PALETTE_BYTES + 0x10000u) /* the largest: 256 by 256 or 512 by 128 */
#define FORMAT_256_COLOURS 0x13u
/* The most one screen shows. */
#define ART_SLOTS 6

/* The room has the photo, then the art. The landscapes of the campaign's planets, 256 by 64, take the
 * photo's place: no screen shows both. */
#define THUMB_BYTES (PALETTE_BYTES + 0x4000u)
#define THUMB_SLOTS 12
_Static_assert(THUMB_SLOTS* THUMB_BYTES <= PHOTO_BYTES, "the landscapes fit the photo's room");
#define ART_AT PHOTO_BYTES
#define ROOM_BYTES (ART_AT + ART_SLOTS * ART_BYTES)

/* The HUD's numbers of the weapons, in the create screen's order (0x004EE678 of level 0, which has them
 * with 0x10000 for an icon; the HUD's table (0x0045EB08) is searched for the low half alone). */
static const int WEAPON_ICONS[RAC4_WEAPONS] =
    {0x753D, 0x7541, 0x7540, 0x7542, 0x753E, 0x753A, 0x753B, 0x753C};

int func_0045EB60(int icon, int frame);
unsigned long long func_0045EC28(int number);

uint32_t openrac_lib_wad_decompress(const uint8_t* src, uint8_t* dst, uint32_t capacity);

/* A picture read from the disc. One it does not give is remembered too, with no width. */
struct picture {
    int id;
    unsigned used;
    openrac_game_ui_image image;
};

static struct picture g_photo, g_art[ART_SLOTS], g_thumbs[THUMB_SLOTS];
static unsigned g_clock;

void rac4_front_pictures_reset(void) {
    memset(&g_photo, 0, sizeof g_photo);
    memset(g_art, 0, sizeof g_art);
    memset(g_thumbs, 0, sizeof g_thumbs);
}

/* Reads the file of the table's entry `entry`, in the group that starts at `start`. The caller frees
 * it. */
uint8_t* rac4_front_read_file(gaddr start, gaddr entry, uint32_t least) {
    const uint64_t sector = (uint64_t)GREF(uint32_t, start) + GREF(uint32_t, entry);
    const uint32_t bytes = GREF(uint32_t, entry + 4u) * SECTOR;
    uint8_t* file = bytes >= least && bytes <= 0x200000u ? malloc(bytes) : NULL;

    if (file != NULL && !openrac_disc_read(sector * SECTOR, file, bytes)) {
        free(file);
        file = NULL;
    }

    return file;
}

int rac4_front_photo_pixels(int map, int side, uint8_t* rgba) {
    uint8_t* file = rac4_front_read_file(
        SCREENS_START, SCREENS + 8u * (gaddr)map, SCREEN_HEADER + 4u * SCREEN_SIDE * SCREEN_SIDE
    );
    int32_t sides[2] = {0, 0};

    if (file == NULL) {
        return 0;
    }

    memcpy(sides, file, sizeof sides);

    if (sides[0] != SCREEN_SIDE || sides[1] != SCREEN_SIDE) {
        free(file);
        return 0;
    }

    const uint8_t* from = file + SCREEN_HEADER;
    const int by = SCREEN_SIDE / side;

    for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
            for (int k = 0; k < 3; k++) {
                int sum = by * by / 2;

                for (int n = 0; n < by * by; n++) {
                    sum += from[4 * ((y * by + n / by) * SCREEN_SIDE + x * by + n % by) + k];
                }

                rgba[4 * (y * side + x) + k] = (uint8_t)(sum / (by * by));
            }

            rgba[4 * (y * side + x) + 3] = 0x80;
        }
    }

    free(file);

    return 1;
}

/* Reads the photo of map `map` to `at`. */
static int read_photo(int map, uint32_t at, openrac_game_ui_image* out) {
    static uint8_t small[PHOTO_BYTES];

    if (!rac4_front_photo_pixels(map, PHOTO_SIDE, small)) {
        return 0;
    }

    openrac_front_hand_over(at, small, sizeof small);
    *out = (openrac_game_ui_image){.pixels = at,
                                   .width = PHOTO_SIDE,
                                   .height = PHOTO_SIDE,
                                   .bits = 32};

    return 1;
}

/* Reads the picture file of `size` bytes at `from` on the disc, compressed or not, to the `room` bytes
 * at `at`. */
static int read_picture(
    uint64_t from, uint32_t size, uint32_t at, uint32_t room, openrac_game_ui_image* out
) {
    static uint8_t picture[PICTURE_HEADER + ART_BYTES];

    uint32_t packed = 0, bytes = 0, head[3] = {0, 0, 0};

    /* A file on its own ends with its last sector. */
    if (size < PICTURE_HEADER || size > sizeof picture + SECTOR) {
        return 0;
    }

    uint8_t* const data = malloc(size);

    if (data == NULL) {
        return 0;
    }

    /* A compressed file tells its own length after the three letters. */
    if (!openrac_disc_read(from, data, size)) {
        free(data);
        return 0;
    }
    if (memcmp(data, "WAD", 3) == 0) {
        memcpy(&packed, data + 3, sizeof packed);
        bytes = packed != 0 && packed <= size
                    ? openrac_lib_wad_decompress(data, picture, sizeof picture)
                    : 0;
    } else {
        bytes = size < sizeof picture ? size : sizeof picture;
        memcpy(picture, data, bytes);
    }

    free(data);

    if (bytes < PICTURE_HEADER + PALETTE_BYTES || memcmp(picture, "2FIP", 4) != 0) {
        return 0;
    }

    memcpy(head, picture + 8, sizeof head);

    if (head[0] > 512u || head[1] > 512u || head[2] != FORMAT_256_COLOURS
        || PICTURE_HEADER + PALETTE_BYTES + head[0] * head[1] > bytes
        || PALETTE_BYTES + head[0] * head[1] > room) {
        return 0;
    }

    openrac_front_hand_over(at, picture + PICTURE_HEADER, PALETTE_BYTES);
    openrac_front_hand_over(
        at + PALETTE_BYTES, picture + PICTURE_HEADER + PALETTE_BYTES, head[0] * head[1]
    );
    *out = (openrac_game_ui_image){.palette = at,
                                   .pixels = at + PALETTE_BYTES,
                                   .width = (uint16_t)head[0],
                                   .height = (uint16_t)head[1],
                                   .bits = 8,
                                   .swizzled = OPENRAC_UI_SWIZZLED_PALETTE};

    return 1;
}

/* Reads the campaign's picture whose place the table has at `entry`. */
static int read_campaign(gaddr entry, uint32_t at, uint32_t room, openrac_game_ui_image* out) {
    const uint64_t sector = (uint64_t)GREF(uint32_t, CAMPAIGN_START) + GREF(uint32_t, entry);

    return read_picture(sector * SECTOR, GREF(uint32_t, entry + 4u) * SECTOR, at, room, out);
}

/* Reads the picture `id` of the menus' art or of the campaign's large ones to `at`. */
static int read_art(int id, uint32_t at, openrac_game_ui_image* out) {
    if (id >= OPENRAC_FRONT_ART && id < OPENRAC_FRONT_ART + ART_PICTURES) {
        const uint64_t file =
            ((uint64_t)GREF(uint32_t, SCREENS_START) + GREF(uint32_t, ART_FILE)) * SECTOR;
        uint32_t place[2] = {0, 0};

        return openrac_disc_read(
                   file + ART_PLACES + 8u * (unsigned)(id - OPENRAC_FRONT_ART), place, sizeof place
               )
               && read_picture(file + place[0], place[1], at, ART_BYTES, out);
    }

    return read_campaign(
        id == OPENRAC_FRONT_COOP_FACES  ? COOP_FACES
        : id == OPENRAC_FRONT_COOP_TEAM ? COOP_PAIR
        : id >= OPENRAC_FRONT_PLANET_GLOBE
            ? PLANET_GLOBES + 8u * (gaddr)(id - OPENRAC_FRONT_PLANET_GLOBE)
            : PLANET_BANNERS + 8u * (gaddr)(id - OPENRAC_FRONT_PLANET_BANNER),
        at,
        ART_BYTES,
        out
    );
}

static int photo(int id, uint32_t room, openrac_game_ui_image* out) {
    if (g_photo.id != id) {
        memset(g_thumbs, 0, sizeof g_thumbs);
        memset(&g_photo, 0, sizeof g_photo);
        g_photo.id = id;
        read_photo(id - RAC4_FRONT_MAP_PHOTO, room, &g_photo.image);
    }

    *out = g_photo.image;

    return out->width != 0;
}

/* Returns the one of the `count` pictures that is `id`, or the one not shown for the longest time,
 * which makes room for it. */
static struct picture* slot_of(struct picture* pictures, int count, int id) {
    struct picture* slot = &pictures[0];

    g_clock++;

    for (int n = 0; n < count; n++) {
        if (pictures[n].id == id) {
            slot = &pictures[n];
            break;
        }

        if (pictures[n].used < slot->used) {
            slot = &pictures[n];
        }
    }

    slot->used = g_clock;

    return slot;
}

static int thumb(int id, uint32_t room, openrac_game_ui_image* out) {
    struct picture* const slot = slot_of(g_thumbs, THUMB_SLOTS, id);

    if (slot->id != id) {
        g_photo.id = 0;
        slot->id = id;
        slot->image = (openrac_game_ui_image){0};
        read_campaign(
            PLANET_THUMBS + 8u * (gaddr)(id - OPENRAC_FRONT_PLANET_THUMB),
            room + (uint32_t)(slot - g_thumbs) * THUMB_BYTES,
            THUMB_BYTES,
            &slot->image
        );
    }

    *out = slot->image;

    return out->width != 0;
}

static int art(int id, uint32_t room, openrac_game_ui_image* out) {
    struct picture* const slot = slot_of(g_art, ART_SLOTS, id);

    if (slot->id != id) {
        slot->id = id;
        slot->image = (openrac_game_ui_image){0};
        read_art(id, room + ART_AT + (uint32_t)(slot - g_art) * ART_BYTES, &slot->image);
    }

    *out = slot->image;

    return out->width != 0;
}

int rac4_front_picture(int id, openrac_game_ui_image* out) {
    uint32_t bytes;
    const uint32_t room = openrac_front_image_room(&bytes);

    /* The score panel outlives the map that supplied it. */
    if (bytes < ROOM_BYTES + RAC4_PANEL_BYTES) {
        return 0;
    }

    if (id >= OPENRAC_FRONT_ART && id < OPENRAC_FRONT_ART + ART_PICTURES) {
        return art(id, room, out);
    }

    if ((id >= OPENRAC_FRONT_PLANET_BANNER && id < OPENRAC_FRONT_PLANET_THUMB)
        || id == OPENRAC_FRONT_COOP_FACES || id == OPENRAC_FRONT_COOP_TEAM) {
        return art(id, room, out);
    }

    if (id >= OPENRAC_FRONT_PLANET_THUMB && id < OPENRAC_FRONT_PLANET_THUMB + PLANETS) {
        return thumb(id, room, out);
    }

    if (id >= RAC4_FRONT_WEAPON && id < RAC4_FRONT_WEAPON + RAC4_WEAPONS) {
        return rac4_texture_image(
            func_0045EC28(func_0045EB60(WEAPON_ICONS[id - RAC4_FRONT_WEAPON], 0)), out
        );
    }

    return id >= RAC4_FRONT_MAP_PHOTO && id < RAC4_FRONT_MAP_PHOTO + MP_MAPS
           && photo(id, room, out);
}
